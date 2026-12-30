// SPDX-License-Identifier: MIT
// Tests for kay::JobSystem: every index once, dependencies, nested jobs, one thread, many jobs, main-thread
// jobs and the destruction that waits. Each test creates its own job system: one at a time per process.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "../AllocationCounter.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"

using kay::Job;
using kay::JobSystem;
using kay::JobSystemDesc;
using kay::MainThreadJob;
using kay::u32;
using kay::u64;
using kay::usize;

namespace
{

[[nodiscard]] JobSystem createJobSystem(u32 threadCount)
{
    JobSystemDesc desc;
    desc.threadCount = threadCount;
    std::optional<JobSystem> jobs = JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    return std::move(*jobs);
}

} // namespace

TEST_CASE("core::JobSystem: the default count has one thread per hardware thread and the main one is 0")
{
    std::optional<JobSystem> jobs = JobSystem::create();
    REQUIRE(jobs.has_value());
    const u32 hardware = std::max(std::thread::hardware_concurrency(), 1u);
    CHECK(jobs->threadCount() == std::min(hardware, JobSystemDesc{}.maxThreads));
    CHECK(jobs->threadIndex() == 0u);
    // A thread of no job system has no index.
    u32 outside = 0;
    std::thread([&] { outside = jobs->threadIndex(); }).join();
    CHECK(outside == JobSystem::kNoThread);
}

TEST_CASE("core::JobSystem: parallelFor visits every index exactly once")
{
    for (const u32 threadCount : {1u, 2u, 4u})
    {
        CAPTURE(threadCount);
        JobSystem jobs = createJobSystem(threadCount);
        CHECK(jobs.threadCount() == threadCount);
        for (const u32 minBatch : {1u, 7u, 1000u})
        {
            CAPTURE(minBatch);
            constexpr u32 kCount = 10'007;
            std::vector<std::atomic<u32>> visits(kCount);
            std::atomic<u32> badThreads = 0;
            jobs.parallelFor(kCount, minBatch,
                             [&](u32 begin, u32 end, u32 thread)
                             {
                                 if (thread >= threadCount)
                                 {
                                     badThreads.fetch_add(1);
                                 }
                                 for (u32 i = begin; i < end; ++i)
                                 {
                                     visits[i].fetch_add(1, std::memory_order_relaxed);
                                 }
                             });
            u32 wrong = 0;
            for (const std::atomic<u32>& count : visits)
            {
                wrong += count.load() == 1 ? 0u : 1u;
            }
            CHECK(wrong == 0u);
            CHECK(badThreads.load() == 0u);
        }
        // An empty loop calls nothing.
        bool called = false;
        jobs.parallelFor(0, 1, [&](u32, u32, u32) { called = true; });
        CHECK_FALSE(called);
    }
}

TEST_CASE("core::JobSystem: parallelFor allocates no memory")
{
    JobSystem jobs = createJobSystem(4);
    std::atomic<u32> sum = 0;
    kay::tests::AllocationCounter counter(kay::tests::AllocationCounter::Threads::Every);
    for (u32 run = 0; run < 100; ++run)
    {
        jobs.parallelFor(16, 1, [&sum](u32 begin, u32 end, u32) { sum.fetch_add(end - begin); });
    }
    counter.stop();
    CHECK(sum.load() == 1600u);
    INFO(counter.report());
    CHECK(counter.count() == 0u);
}

TEST_CASE("core::JobSystem: dependencies run in order and nested jobs run inside a job")
{
    for (const u32 threadCount : {1u, 4u})
    {
        CAPTURE(threadCount);
        JobSystem jobs = createJobSystem(threadCount);
        // a -> (b, c) -> d: b and c read what a wrote, d what b and c wrote.
        std::atomic<u32> step = 0;
        u32 aSaw = 99;
        u32 bSaw = 99;
        u32 cSaw = 99;
        u32 dSaw = 99;
        Job a([&](u32, u32, u32) { aSaw = step.fetch_add(1); });
        Job b([&](u32, u32, u32) { bSaw = step.fetch_add(1); });
        Job c([&](u32, u32, u32) { cSaw = step.fetch_add(1); });
        Job d([&](u32, u32, u32) { dSaw = step.fetch_add(1); });
        b.dependsOn(a);
        c.dependsOn(a);
        d.dependsOn(b);
        d.dependsOn(c);
        jobs.submit(a);
        jobs.wait(d);
        CHECK(a.isDone());
        CHECK(b.isDone());
        CHECK(c.isDone());
        CHECK(aSaw == 0u);
        CHECK((bSaw == 1u || bSaw == 2u));
        CHECK((cSaw == 1u || cSaw == 2u));
        CHECK(bSaw != cSaw);
        CHECK(dSaw == 3u);

        // A job that submits and waits for others, once for each of its 8 indices, in whatever batches the
        // job system makes: the waiting thread runs jobs meanwhile.
        std::atomic<u32> inner = 0;
        Job outer(
            [&](u32 begin, u32 end, u32)
            {
                for (u32 i = begin; i < end; ++i)
                {
                    jobs.parallelFor(100, 1,
                                     [&](u32 first, u32 last, u32) { inner.fetch_add(last - first); });
                }
            },
            8);
        jobs.submit(outer);
        jobs.wait(outer);
        CHECK(inner.load() == 800u);

        // The chain submitted again once it has finished: the jobs that depend on a run again too.
        jobs.submit(a);
        jobs.wait(d);
        CHECK(aSaw == 4u);
        CHECK(dSaw == 7u);
    }
}

TEST_CASE("core::JobSystem: with one thread waiting runs the jobs on the calling thread")
{
    JobSystem jobs = createJobSystem(1);
    std::thread::id ranOn;
    Job job([&](u32, u32, u32) { ranOn = std::this_thread::get_id(); });
    jobs.submit(job);
    jobs.wait(job);
    CHECK(job.isDone());
    CHECK(ranOn == std::this_thread::get_id());
    jobs.waitForAll();
}

TEST_CASE("core::JobSystem: 100000 tiny jobs all finish")
{
    JobSystem jobs = createJobSystem(0);
    constexpr usize kJobs = 100'000;
    std::atomic<u32> done = 0;
    std::vector<std::unique_ptr<Job>> list;
    list.reserve(kJobs);
    for (usize i = 0; i < kJobs; ++i)
    {
        list.push_back(
            std::make_unique<Job>([&](u32, u32, u32) { done.fetch_add(1, std::memory_order_relaxed); }));
        jobs.submit(*list.back());
    }
    jobs.waitForAll();
    CHECK(done.load() == kJobs);
    usize running = 0;
    for (const std::unique_ptr<Job>& job : list)
    {
        running += job->isDone() ? usize{0} : usize{1};
    }
    CHECK(running == 0u);
}

TEST_CASE("core::JobSystem: main-thread jobs run only on the main thread")
{
    JobSystem jobs = createJobSystem(4);
    const std::thread::id mainThread = std::this_thread::get_id();
    std::thread::id ranOn;
    u32 indexSeen = JobSystem::kNoThread;
    MainThreadJob onMain(
        [&]
        {
            ranOn = std::this_thread::get_id();
            indexSeen = jobs.threadIndex();
        });
    // Queued by a job on another thread, run while the main thread waits for it.
    Job queue([&](u32, u32, u32) { jobs.submit(onMain); });
    jobs.submit(queue);
    jobs.wait(queue);
    jobs.wait(onMain);
    CHECK(onMain.isDone());
    CHECK(ranOn == mainThread);
    CHECK(indexSeen == 0u);

    // runMainThreadJobs runs what is queued.
    bool ran = false;
    MainThreadJob second([&] { ran = true; });
    jobs.submit(second);
    jobs.runMainThreadJobs();
    CHECK(ran);
    CHECK(second.isDone());
}

TEST_CASE("core::JobSystem: the destruction waits for the jobs that run")
{
    constexpr usize kJobs = 32;
    std::atomic<u32> finished = 0;
    // The jobs outlive the job system: they are destroyed after it.
    std::vector<std::unique_ptr<Job>> list;
    {
        JobSystem jobs = createJobSystem(4);
        for (usize i = 0; i < kJobs; ++i)
        {
            list.push_back(std::make_unique<Job>(
                [&](u32, u32, u32)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    finished.fetch_add(1);
                }));
            jobs.submit(*list.back());
        }
    }
    CHECK(finished.load() == kJobs);
}

TEST_CASE("core::JobSystem: the moved-to job system keeps working")
{
    std::optional<JobSystem> created = JobSystem::create();
    REQUIRE(created.has_value());
    JobSystem jobs = std::move(*created);
    created.reset(); // the moved-from one does nothing when destroyed
    std::atomic<u32> sum = 0;
    jobs.parallelFor(1000, 10, [&](u32 begin, u32 end, u32) { sum.fetch_add(end - begin); });
    CHECK(sum.load() == 1000u);
}

// Not a check: the cost of the job system on this machine, for the measurements of M7.1 in TODO.md. Run it
// with kay-tests --test-case='core::JobSystem: cost*' --no-skip -s.
TEST_CASE("core::JobSystem: cost of an empty job and speedup of a parallelFor" * doctest::skip())
{
    JobSystem jobs = createJobSystem(0);
    // An empty job: submitted and waited for one at a time, then 100000 submitted together.
    constexpr u32 kRounds = 20'000;
    Job empty([](u32, u32, u32) {});
    kay::Stopwatch single;
    for (u32 i = 0; i < kRounds; ++i)
    {
        jobs.submit(empty);
        jobs.wait(empty);
    }
    const double singleNs = static_cast<double>(single.elapsedNanoseconds()) / kRounds;
    constexpr usize kMany = 100'000;
    std::vector<std::unique_ptr<Job>> list;
    list.reserve(kMany);
    for (usize i = 0; i < kMany; ++i)
    {
        list.push_back(std::make_unique<Job>([](u32, u32, u32) {}));
    }
    kay::Stopwatch many;
    for (const std::unique_ptr<Job>& job : list)
    {
        jobs.submit(*job);
    }
    jobs.waitForAll();
    const double manyNs = static_cast<double>(many.elapsedNanoseconds()) / kMany;

    // A loop with some work per index: one thread against all of them.
    constexpr u32 kCount = 1u << 22;
    std::vector<float> values(kCount, 1.0f);
    const auto work = [&](u32 begin, u32 end, u32)
    {
        for (u32 i = begin; i < end; ++i)
        {
            float x = values[i];
            for (int k = 0; k < 64; ++k)
            {
                x = x * 1.0001f + 0.5f;
            }
            values[i] = x;
        }
    };
    kay::Stopwatch serial;
    work(0, kCount, 0);
    const double serialMs = serial.elapsedMilliseconds();
    kay::Stopwatch parallel;
    jobs.parallelFor(kCount, 4096, work);
    const double parallelMs = parallel.elapsedMilliseconds();
    MESSAGE("threads: " << jobs.threadCount() << "; empty job submitted and waited for: " << singleNs
                        << " ns; 100000 empty jobs: " << manyNs << " ns each; parallelFor: " << serialMs
                        << " ms on one thread, " << parallelMs << " ms on all, speedup "
                        << serialMs / parallelMs);
    CHECK(values[0] > 1.0f);
}
