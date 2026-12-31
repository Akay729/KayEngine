// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "kay/core/Types.h"

namespace kay
{

struct JobSystemDesc
{
    /// The threads that run jobs, the one that creates the job system included. 0: one per hardware thread,
    /// at most maxThreads. 1: no thread is created, and the jobs run on the calling thread while it waits for
    /// them (JobSystem::wait, parallelFor): for tests and comparisons.
    u32 threadCount = 0;
    /// The most threads the default count gives (threadCount 0).
    u32 maxThreads = 32;
};

/// A job: a function called over the indices from 0 to `count`, which the job system splits into batches of
/// at least `minBatch` indices and runs on its threads. Submit it with JobSystem::submit, and wait for it
/// with JobSystem::wait before destroying it, or before submitting it again: the job system keeps its address
/// while it runs, so a Job does not move. The function runs on any thread of the job system, several batches
/// at the same time: what it writes must not overlap between batches, and it must not use the window, the
/// input or rhi, except to record a part of a rendering (rhi::CommandList::beginPart). It may submit and wait
/// for other jobs.
class Job
{
public:
    /// The batch `begin` to `end` (excluded), on the thread `thread` (JobSystem::threadIndex).
    using Function = std::function<void(u32 begin, u32 end, u32 thread)>;

    explicit Job(Function function, u32 count = 1, u32 minBatch = 1);
    ~Job();
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;
    Job(Job&&) = delete;
    Job& operator=(Job&&) = delete;

    /// The job starts only when `other` has finished: submit `other`, not this one, which starts by itself.
    /// Call it before submitting either; a job can depend on several others, and several jobs on one.
    void dependsOn(const Job& other);
    /// False while it is submitted and not finished.
    [[nodiscard]] bool isDone() const;

private:
    friend class JobSystem;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

/// A job that runs only on the thread that created the job system, the main one: for the calls that SDL wants
/// there. It runs when that thread calls JobSystem::runMainThreadJobs or waits for it. Like a Job, it does
/// not move, and it outlives its execution.
class MainThreadJob
{
public:
    explicit MainThreadJob(std::function<void()> function);
    ~MainThreadJob();
    MainThreadJob(const MainThreadJob&) = delete;
    MainThreadJob& operator=(const MainThreadJob&) = delete;
    MainThreadJob(MainThreadJob&&) = delete;
    MainThreadJob& operator=(MainThreadJob&&) = delete;

    [[nodiscard]] bool isDone() const;

private:
    friend class JobSystem;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

/// The job system, on enkiTS: a thread for each hardware thread, the main one included, each with its own
/// queue, from which the others take jobs when theirs is empty (work stealing). Whoever waits for a job runs
/// other jobs meanwhile, so waiting inside a job does not block a thread. One job system at a time per
/// process: enkiTS keeps the number of each thread in a thread_local variable (ARCHITECTURE.md §8). The
/// thread that creates it is the main thread, number 0; only that thread destroys it.
class JobSystem
{
public:
    /// What threadIndex returns on a thread that does not belong to the job system.
    static constexpr u32 kNoThread = 0xFFFFFFFF;

    /// Starts the threads, named kay-job-1, kay-job-2... (visible in gdb and in Tracy).
    [[nodiscard]] static std::optional<JobSystem> create(const JobSystemDesc& desc = {});
    /// Waits for every job submitted, then stops the threads.
    ~JobSystem();
    JobSystem(JobSystem&& other) noexcept;
    JobSystem& operator=(JobSystem&& other) noexcept;
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    /// The threads that run jobs, the main one included: index the data of each thread with threadIndex.
    [[nodiscard]] u32 threadCount() const;
    /// 0 on the main thread, from 1 to threadCount() - 1 on the threads of the job system, kNoThread on the
    /// others.
    [[nodiscard]] u32 threadIndex() const;

    /// Starts `job`, which must not be running. A job that depends on others starts when they finish, and is
    /// not submitted. When the queue of the calling thread has no place for it, `job` runs before submit
    /// returns: do not hold a lock that it takes.
    void submit(Job& job);
    /// Returns when `job` has finished; meanwhile the calling thread runs other jobs.
    void wait(const Job& job);
    /// Calls `function` over the indices from 0 to `count` in batches of at least `minBatch`, on all the
    /// threads, the calling one included, and returns when every batch has run. It allocates no memory, so a
    /// frame can call it.
    void parallelFor(u32 count, u32 minBatch, const Job::Function& function);

    /// Queues `job` for the main thread; from any thread of the job system.
    void submit(MainThreadJob& job);
    /// Runs the queued main-thread jobs; only on the main thread.
    void runMainThreadJobs();
    /// Returns when `job` has run; on the main thread it runs the queued main-thread jobs meanwhile.
    void wait(const MainThreadJob& job);

    /// Returns when every job submitted has finished; only on the main thread.
    void waitForAll();

private:
    struct Impl;
    explicit JobSystem(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay
