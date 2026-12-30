// SPDX-License-Identifier: MIT
#include "kay/core/JobSystem.h"

#include <algorithm>
#include <format>
#include <thread>
#include <utility>
#include <vector>

#include <TaskScheduler.h>

#if defined(__linux__)
#    include <pthread.h>
#endif

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay
{
namespace
{

// A batch of a Job is an enkiTS task set: ExecuteRange calls the job's function.
class TaskSet final : public enki::ITaskSet
{
public:
    TaskSet(Job::Function function, u32 count, u32 minBatch)
        : enki::ITaskSet(count, std::max(minBatch, 1u)), m_function(std::move(function))
    {
    }

    void ExecuteRange(enki::TaskSetPartition range, uint32_t thread) override
    {
        KAY_PROFILE_ZONE("Job");
        m_function(range.start, range.end, thread);
    }

private:
    Job::Function m_function;
};

// The task set of JobSystem::parallelFor, on the stack: it only refers to the function of its caller, who
// waits for it.
class BorrowedTaskSet final : public enki::ITaskSet
{
public:
    BorrowedTaskSet(const Job::Function& function, u32 count, u32 minBatch)
        : enki::ITaskSet(count, std::max(minBatch, 1u)), m_function(function)
    {
    }

    void ExecuteRange(enki::TaskSetPartition range, uint32_t thread) override
    {
        KAY_PROFILE_ZONE("Job");
        m_function(range.start, range.end, thread);
    }

private:
    const Job::Function& m_function;
};

// A main-thread job is an enkiTS pinned task on thread 0, the one that initialized the scheduler.
class PinnedTask final : public enki::IPinnedTask
{
public:
    explicit PinnedTask(std::function<void()> function)
        : enki::IPinnedTask(0), m_function(std::move(function))
    {
    }

    void Execute() override
    {
        KAY_PROFILE_ZONE("Main-thread job");
        m_function();
    }

private:
    std::function<void()> m_function;
};

// enkiTS calls it at the start of each of its threads: the name shows in gdb, top -H and Tracy. Linux allows
// 15 characters.
void nameJobThread(uint32_t thread)
{
    char name[16] = {};
    static_cast<void>(std::format_to_n(name, sizeof(name) - 1, "kay-job-{}", thread));
#if defined(__linux__)
    pthread_setname_np(pthread_self(), name);
#endif // Windows (M18.2): SetThreadDescription
    KAY_PROFILE_THREAD(name);
}

} // namespace

struct Job::Impl
{
    TaskSet task;
    // enkiTS keeps a pointer to each Dependency until it is cleared: they live here, and do not move.
    std::vector<std::unique_ptr<enki::Dependency>> dependencies;

    Impl(Function function, u32 count, u32 minBatch) : task(std::move(function), count, minBatch) {}
};

Job::Job(Function function, u32 count, u32 minBatch)
{
    KAY_ASSERT_MSG(function, "a Job needs a function");
    KAY_ASSERT_MSG(count > 0, "a Job runs over at least one index");
    m_impl = std::make_unique<Impl>(std::move(function), count, minBatch);
}

Job::~Job()
{
    KAY_ASSERT_MSG(isDone(), "a Job destroyed while it runs: wait for it first");
}

void Job::dependsOn(const Job& other)
{
    KAY_ASSERT_MSG(isDone() && other.isDone(), "Job::dependsOn on a job that runs");
    std::unique_ptr<enki::Dependency>& dependency =
        m_impl->dependencies.emplace_back(std::make_unique<enki::Dependency>());
    m_impl->task.SetDependency(*dependency, &other.m_impl->task);
}

bool Job::isDone() const
{
    return m_impl->task.GetIsComplete();
}

struct MainThreadJob::Impl
{
    PinnedTask task;

    explicit Impl(std::function<void()> function) : task(std::move(function)) {}
};

MainThreadJob::MainThreadJob(std::function<void()> function)
{
    KAY_ASSERT_MSG(function, "a MainThreadJob needs a function");
    m_impl = std::make_unique<Impl>(std::move(function));
}

MainThreadJob::~MainThreadJob()
{
    KAY_ASSERT_MSG(isDone(), "a MainThreadJob destroyed before it ran: wait for it first");
}

bool MainThreadJob::isDone() const
{
    return m_impl->task.GetIsComplete();
}

struct JobSystem::Impl
{
    enki::TaskScheduler scheduler;
    u32 threadCount = 1;
};

std::optional<JobSystem> JobSystem::create(const JobSystemDesc& desc)
{
    u32 threads = desc.threadCount;
    if (threads == 0)
    {
        // hardware_concurrency may not know: 0.
        threads = std::clamp(std::thread::hardware_concurrency(), 1u, std::max(desc.maxThreads, 1u));
    }
    auto impl = std::make_unique<Impl>();
    impl->threadCount = threads;
    enki::TaskSchedulerConfig config;
    config.numTaskThreadsToCreate = threads - 1; // the calling thread is thread 0
    config.profilerCallbacks.threadStart = &nameJobThread;
    impl->scheduler.Initialize(config);
    logDebug("Job system: {} threads, {} created", threads, threads - 1);
    return JobSystem(std::move(impl));
}

JobSystem::JobSystem(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

JobSystem::~JobSystem()
{
    if (m_impl)
    {
        KAY_ASSERT_MSG(threadIndex() == 0, "a JobSystem destroyed off the thread that created it");
        m_impl->scheduler.WaitforAllAndShutdown();
    }
}

JobSystem::JobSystem(JobSystem&& other) noexcept = default;

JobSystem& JobSystem::operator=(JobSystem&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl)
        {
            m_impl->scheduler.WaitforAllAndShutdown();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

u32 JobSystem::threadCount() const
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::threadCount on a moved-from job system");
    return m_impl->threadCount;
}

u32 JobSystem::threadIndex() const
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::threadIndex on a moved-from job system");
    const uint32_t thread = m_impl->scheduler.GetThreadNum();
    return thread == enki::NO_THREAD_NUM ? kNoThread : thread;
}

void JobSystem::submit(Job& job)
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::submit on a moved-from job system");
    KAY_ASSERT_MSG(job.isDone(), "a Job submitted while it runs");
    KAY_ASSERT_MSG(job.m_impl->dependencies.empty(),
                   "a Job that depends on others starts by itself: submit the jobs it depends on");
    KAY_ASSERT_MSG(threadIndex() != kNoThread, "JobSystem::submit from a thread of no job system");
    m_impl->scheduler.AddTaskSetToPipe(&job.m_impl->task);
}

void JobSystem::wait(const Job& job)
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::wait on a moved-from job system");
    KAY_ASSERT_MSG(threadIndex() != kNoThread, "JobSystem::wait from a thread of no job system");
    // The jobs that this thread runs meanwhile are zones inside this one.
    KAY_PROFILE_ZONE("Wait for job");
    m_impl->scheduler.WaitforTask(&job.m_impl->task);
}

void JobSystem::parallelFor(u32 count, u32 minBatch, const Job::Function& function)
{
    if (count == 0)
    {
        return;
    }
    KAY_ASSERT_MSG(m_impl, "JobSystem::parallelFor on a moved-from job system");
    KAY_ASSERT_MSG(function, "JobSystem::parallelFor needs a function");
    KAY_ASSERT_MSG(threadIndex() != kNoThread, "JobSystem::parallelFor from a thread of no job system");
    BorrowedTaskSet task(function, count, minBatch);
    m_impl->scheduler.AddTaskSetToPipe(&task);
    KAY_PROFILE_ZONE("Wait for job");
    m_impl->scheduler.WaitforTask(&task);
}

void JobSystem::submit(MainThreadJob& job)
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::submit on a moved-from job system");
    KAY_ASSERT_MSG(job.isDone(), "a MainThreadJob submitted while it is queued");
    KAY_ASSERT_MSG(threadIndex() != kNoThread, "JobSystem::submit from a thread of no job system");
    m_impl->scheduler.AddPinnedTask(&job.m_impl->task);
}

void JobSystem::runMainThreadJobs()
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::runMainThreadJobs on a moved-from job system");
    KAY_ASSERT_MSG(threadIndex() == 0, "JobSystem::runMainThreadJobs off the main thread");
    m_impl->scheduler.RunPinnedTasks();
}

void JobSystem::wait(const MainThreadJob& job)
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::wait on a moved-from job system");
    KAY_ASSERT_MSG(threadIndex() != kNoThread, "JobSystem::wait from a thread of no job system");
    m_impl->scheduler.WaitforTask(&job.m_impl->task);
}

void JobSystem::waitForAll()
{
    KAY_ASSERT_MSG(m_impl, "JobSystem::waitForAll on a moved-from job system");
    KAY_ASSERT_MSG(threadIndex() == 0, "JobSystem::waitForAll off the main thread");
    m_impl->scheduler.WaitforAll();
}

} // namespace kay
