// SPDX-License-Identifier: MIT
#include "kay/io/AsyncReader.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#if defined(__linux__)
#    include <pthread.h>
#endif

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/io/FileSystem.h"

namespace kay::io
{
namespace
{

// Whose turn it is: `decode` runs once, unless cancel comes first.
enum class DecodeState : u8
{
    Waiting,
    Started,
    Cancelled,
};

struct Pending
{
    u64 id = 0;
    ReadRequest request;
    // From the thread to the main one, with the lock of the reader. nullopt when it could not be read.
    std::optional<StoredFile> file;
    usize memoryBytes = 0; // of `file`, which `decode` lets go
    // Written by the main thread, with the lock while the thread has the request.
    bool cancelled = false;
    // The main thread makes the jobs and looks at whether they are done; in between, they write these.
    std::atomic<bool> good = true;
    std::atomic<DecodeState> decodeState = DecodeState::Waiting;
    std::unique_ptr<Job> unpack; // the blocks of the file; nullptr when it has none
    std::unique_ptr<Job> decode; // after `unpack`
};

// The queue: sorted, the next to read first.
struct Turn
{
    ReadPriority priority = ReadPriority::Normal;
    u64 id = 0;

    [[nodiscard]] auto operator<=>(const Turn& other) const = default;
};

void nameThread()
{
    static constexpr const char* kName = "kay-io";
#if defined(__linux__)
    pthread_setname_np(pthread_self(), kName);
#endif
    KAY_PROFILE_THREAD(kName);
}

} // namespace

struct AsyncReader::Impl
{
    Impl(const FileSystem& fileSystem, JobSystem& jobSystem, const AsyncReaderDesc& readerDesc)
        : files(fileSystem), jobs(jobSystem), desc(readerDesc)
    {
    }

    // The thread.
    void readFiles();
    // Makes and starts the jobs of a request whose file has been read.
    void startJobs(Pending& pending);
    // Waits for the jobs of a request, helping them.
    void waitForJobs(const Pending& pending);
    [[nodiscard]] static bool isDone(const Pending& pending)
    {
        return (!pending.unpack || pending.unpack->isDone()) && (!pending.decode || pending.decode->isDone());
    }
    void checkMainThread() const
    {
        KAY_ASSERT_MSG(jobs.threadIndex() == 0, "AsyncReader is for the main thread");
    }

    const FileSystem& files;
    JobSystem& jobs;
    const AsyncReaderDesc desc;

    // Of the main thread: the requests that the thread has given back, in that order, whose jobs run.
    std::vector<std::unique_ptr<Pending>> working;
    u64 nextId = 1;
    bool updating = false;

    mutable std::mutex mutex;
    std::condition_variable wake;    // for the thread: a request, room in memory, or the end
    std::condition_variable arrived; // for waitForAll: a file has been read
    std::map<Turn, std::unique_ptr<Pending>> queue;
    Pending* reading = nullptr; // what the thread is reading
    std::vector<std::unique_ptr<Pending>> readDone;
    usize bytesInFlight = 0;
    bool stopping = false;
    AsyncReaderStats stats;

    std::thread thread; // last: it starts when the rest is there
};

void AsyncReader::Impl::readFiles()
{
    nameThread();
    std::unique_lock lock(mutex);
    while (true)
    {
        wake.wait(lock,
                  [this] { return stopping || (!queue.empty() && bytesInFlight < desc.maxBytesInFlight); });
        if (stopping)
        {
            return;
        }
        std::unique_ptr<Pending> pending = std::move(queue.begin()->second);
        queue.erase(queue.begin());
        reading = pending.get();
        lock.unlock();

        const u64 start = monotonicNanoseconds();
        std::optional<StoredFile> file;
        {
            KAY_PROFILE_ZONE("Read file");
            file = files.readStored(pending->request.path); // logs why it cannot
        }
        const u64 nanoseconds = monotonicNanoseconds() - start;

        lock.lock();
        reading = nullptr;
        stats.readNanoseconds += nanoseconds;
        if (file)
        {
            ++stats.filesRead;
            stats.storedBytes += file->storedSize();
            stats.bytes += file->bytes().size();
            pending->memoryBytes = file->memoryBytes();
            bytesInFlight += pending->memoryBytes;
        }
        pending->file = std::move(file);
        readDone.push_back(std::move(pending));
        arrived.notify_one();
    }
}

void AsyncReader::Impl::startJobs(Pending& pending)
{
    Pending* const target = &pending;
    if (pending.file->blockCount() > 0)
    {
        pending.unpack = std::make_unique<Job>(
            [target](u32 begin, u32 end, u32)
            {
                for (u32 block = begin; block < end; ++block)
                {
                    if (target->decodeState == DecodeState::Cancelled || !target->file->unpackBlock(block))
                    {
                        target->good = false;
                    }
                }
            },
            pending.file->blockCount());
    }
    if (pending.request.decode)
    {
        pending.decode = std::make_unique<Job>(
            [target](u32, u32, u32)
            {
                KAY_PROFILE_ZONE("Decode file");
                DecodeState expected = DecodeState::Waiting;
                if (target->good &&
                    target->decodeState.compare_exchange_strong(expected, DecodeState::Started) &&
                    !target->request.decode(target->file->bytes()))
                {
                    target->good = false;
                }
                // Nobody else needs it, and giving megabytes back to the system takes time.
                target->file.reset();
            });
        if (pending.unpack)
        {
            pending.decode->dependsOn(*pending.unpack);
        }
    }
    if (pending.unpack || pending.decode)
    {
        jobs.submit(pending.unpack ? *pending.unpack : *pending.decode);
        if (jobs.threadCount() == 1)
        {
            waitForJobs(pending); // nobody else would run them
        }
    }
}

void AsyncReader::Impl::waitForJobs(const Pending& pending)
{
    for (const Job* const job : {pending.unpack.get(), pending.decode.get()})
    {
        if (job != nullptr)
        {
            jobs.wait(*job);
        }
    }
}

AsyncReader::AsyncReader(const FileSystem& files, JobSystem& jobs, const AsyncReaderDesc& desc)
    : m_impl(std::make_unique<Impl>(files, jobs, desc))
{
    m_impl->checkMainThread();
    KAY_ASSERT_MSG(desc.maxBytesInFlight > 0, "AsyncReaderDesc::maxBytesInFlight: nothing would be read");
    // As for the threads of the job system, a system that cannot start one more ends the program.
    m_impl->thread = std::thread([impl = m_impl.get()] { impl->readFiles(); });
}

AsyncReader::~AsyncReader()
{
    m_impl->checkMainThread();
    {
        const std::scoped_lock lock(m_impl->mutex);
        m_impl->stopping = true;
    }
    m_impl->wake.notify_one();
    m_impl->thread.join();
    for (const std::unique_ptr<Pending>& pending : m_impl->working)
    {
        DecodeState expected = DecodeState::Waiting;
        pending->decodeState.compare_exchange_strong(expected, DecodeState::Cancelled);
    }
    for (const std::unique_ptr<Pending>& pending : m_impl->working)
    {
        m_impl->waitForJobs(*pending);
    }
}

ReadTicket AsyncReader::read(ReadRequest request)
{
    m_impl->checkMainThread();
    auto pending = std::make_unique<Pending>();
    pending->id = m_impl->nextId++;
    pending->request = std::move(request);
    const ReadTicket ticket{pending->id};
    {
        const std::scoped_lock lock(m_impl->mutex);
        const Turn turn{pending->request.priority, pending->id};
        m_impl->queue.emplace(turn, std::move(pending));
    }
    m_impl->wake.notify_one();
    return ticket;
}

void AsyncReader::cancel(ReadTicket ticket)
{
    m_impl->checkMainThread();
    std::unique_ptr<Pending> dropped; // destroyed without the lock: it may hold what the program gave it
    {
        const std::scoped_lock lock(m_impl->mutex);
        for (auto turn = m_impl->queue.begin(); turn != m_impl->queue.end(); ++turn)
        {
            if (turn->first.id == ticket.id)
            {
                dropped = std::move(turn->second);
                m_impl->queue.erase(turn);
                return;
            }
        }
        if (m_impl->reading != nullptr && m_impl->reading->id == ticket.id)
        {
            m_impl->reading->cancelled = true; // update drops it
            return;
        }
        for (const std::unique_ptr<Pending>& pending : m_impl->readDone)
        {
            if (pending->id == ticket.id)
            {
                pending->cancelled = true;
                return;
            }
        }
    }
    for (const std::unique_ptr<Pending>& pending : m_impl->working)
    {
        if (pending != nullptr && pending->id == ticket.id)
        {
            pending->cancelled = true;
            DecodeState expected = DecodeState::Waiting;
            if (!pending->decodeState.compare_exchange_strong(expected, DecodeState::Cancelled) &&
                expected == DecodeState::Started)
            {
                m_impl->waitForJobs(*pending);
            }
            return;
        }
    }
}

void AsyncReader::update()
{
    Impl& impl = *m_impl;
    impl.checkMainThread();
    KAY_ASSERT_MSG(!impl.updating, "AsyncReader::update from a function of a request");
    std::vector<std::unique_ptr<Pending>> arrived;
    {
        const std::scoped_lock lock(impl.mutex);
        arrived.swap(impl.readDone);
    }
    if (arrived.empty() && impl.working.empty())
    {
        return;
    }
    KAY_PROFILE_ZONE("Update reader");
    impl.updating = true;
    for (std::unique_ptr<Pending>& pending : arrived)
    {
        if (!pending->file)
        {
            pending->good = false;
        }
        else if (!pending->cancelled)
        {
            impl.startJobs(*pending);
        }
        impl.working.push_back(std::move(pending));
    }
    // By index: the functions of the requests add to the queue and mark requests as cancelled, but nothing
    // else touches this list.
    usize released = 0;
    for (usize i = 0; i < impl.working.size(); ++i)
    {
        if (!Impl::isDone(*impl.working[i]))
        {
            continue;
        }
        const std::unique_ptr<Pending> pending = std::move(impl.working[i]);
        released += pending->memoryBytes;
        if (!pending->cancelled && pending->request.finished)
        {
            const bool good = pending->good;
            pending->request.finished(
                {good, good && pending->file ? pending->file->bytes() : std::span<const std::byte>()});
        }
    }
    std::erase(impl.working, nullptr);
    impl.updating = false;
    if (released > 0)
    {
        {
            const std::scoped_lock lock(impl.mutex);
            impl.bytesInFlight -= released;
        }
        impl.wake.notify_one();
    }
}

void AsyncReader::waitForAll()
{
    Impl& impl = *m_impl;
    while (true)
    {
        update();
        if (!impl.working.empty())
        {
            impl.waitForJobs(*impl.working.front());
            continue;
        }
        std::unique_lock lock(impl.mutex);
        if (impl.queue.empty() && impl.reading == nullptr && impl.readDone.empty())
        {
            return;
        }
        impl.arrived.wait(lock, [&impl] { return !impl.readDone.empty(); });
    }
}

usize AsyncReader::pendingCount() const
{
    const std::scoped_lock lock(m_impl->mutex);
    // update leaves nullptr in the place of those that it has just finished.
    const auto working =
        std::ranges::count_if(m_impl->working, [](const auto& pending) { return pending != nullptr; });
    return m_impl->queue.size() + (m_impl->reading != nullptr ? 1 : 0) + m_impl->readDone.size() +
           static_cast<usize>(working);
}

AsyncReaderStats AsyncReader::stats() const
{
    const std::scoped_lock lock(m_impl->mutex);
    return m_impl->stats;
}

} // namespace kay::io
