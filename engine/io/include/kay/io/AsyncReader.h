// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{

class FileSystem;

// Which file is read next: one of High before every Normal, one of Normal before every Low. With the same
// priority, the one asked for first.
enum class ReadPriority : u8
{
    High,
    Normal,
    Low,
};

struct ReadResult
{
    // False when the file cannot be read, is damaged, or ReadRequest::decode says so: the log has why.
    bool succeeded = false;
    // The file, which goes away when ReadRequest::finished returns; empty without success, and for a request
    // with a `decode`, whose thread has already let it go.
    std::span<const std::byte> bytes;
};

struct ReadRequest
{
    std::string path; // of the FileSystem, such as "content:/.cooked/0123.kmesh"
    ReadPriority priority = ReadPriority::Normal;
    // 0: the whole file. Otherwise at least its first `startBytes`, or all it has when they are fewer
    // (FileSystem::readStored).
    u64 startBytes = 0;
    // What takes time to do with the bytes: called on a thread of the job system, once, like a Job. False
    // when they are not what they should be. Can be empty.
    std::function<bool(std::span<const std::byte> bytes)> decode;
    // Called on the main thread, by update or waitForAll, once, when everything else is done.
    std::function<void(const ReadResult& result)> finished;
};

// Names a request, for AsyncReader::cancel.
struct ReadTicket
{
    u64 id = 0; // 0: none

    [[nodiscard]] bool operator==(const ReadTicket& other) const = default;
};

struct AsyncReaderDesc
{
    // How many bytes may be in memory between the disk and ReadRequest::finished: past it the thread reads
    // nothing else, but for the file that goes past it. It keeps a long queue from filling the memory when
    // the threads that decode are slower than the disk.
    usize maxBytesInFlight = 64 * 1024 * 1024;
};

// From when the reader was made.
struct AsyncReaderStats
{
    u32 filesRead = 0;       // from the disk, those cancelled or damaged included
    u64 storedBytes = 0;     // as they are on the disk
    u64 bytes = 0;           // of the files, decompressed
    u64 readNanoseconds = 0; // that the thread has spent reading: with storedBytes, the speed of the disk
};

// Reads files while the program does something else: a thread of its own, "kay-io", waits for the disk, one
// file at a time, and the job system decompresses the blocks (Package.h) and decodes. Only what is in
// ReadRequest::finished takes time of the main thread.
//
//     AsyncReader reader(files, jobs);
//     auto mesh = std::make_shared<std::optional<SceneMesh>>();
//     ReadRequest request;
//     request.path = "content:/.cooked/0123.kmesh";
//     request.decode = [mesh](std::span<const std::byte> bytes)
//     {
//         *mesh = readCookedMesh(bytes, "the mesh");
//         return mesh->has_value();
//     };
//     request.finished = [mesh](const ReadResult& result) { if (result.succeeded) { ... } };
//     const ReadTicket ticket = reader.read(std::move(request));
//     while (running)
//     {
//         reader.update(); // once per frame
//     }
//
// Every function is for the main thread, the one that made the job system. The file system and the job system
// must outlive the reader; mount everything before it.
class AsyncReader
{
public:
    AsyncReader(const FileSystem& files, JobSystem& jobs, const AsyncReaderDesc& desc = {});
    // Gives up what is not finished, without calling anything: it waits for the file being read, and for the
    // jobs that run.
    ~AsyncReader();
    AsyncReader(const AsyncReader&) = delete;
    AsyncReader& operator=(const AsyncReader&) = delete;

    // Queues a request; never waits.
    ReadTicket read(ReadRequest request);
    // Gives up a request: when it returns, neither of its functions runs, nor will. It waits only when
    // `decode` is running. Nothing happens for a request that is finished, or for a ticket that names none.
    void cancel(ReadTicket ticket);

    // Gives the files that have been read to the job system, and calls `finished` for the requests that are
    // done; the functions can call read and cancel. It does not wait: with a job system of one thread,
    // though, it runs the jobs itself. A frame with nothing to do costs a lock.
    void update();
    // Returns when every request is finished, those that `finished` adds included. The calling thread helps
    // with the jobs.
    void waitForAll();

    // The requests that are not finished yet.
    [[nodiscard]] usize pendingCount() const;
    [[nodiscard]] AsyncReaderStats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::io
