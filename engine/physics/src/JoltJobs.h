// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <memory>

#include "Jolt.h"
#include "kay/core/JobSystem.h"

namespace kay::physics
{

// The jobs of Jolt on the threads of the engine. A step of Jolt makes many small jobs, adds them to a barrier
// and waits for it; who waits runs those that nobody has taken yet, so handing a job to the other threads
// only makes it start sooner. That is what lets this class do without a queue of its own: a job that finds no
// free place among kSlots, or in the queue of its thread, or a job system without other threads, is left to
// who waits.
class JoltJobs final : public JPH::JobSystemWithBarrier
{
public:
    explicit JoltJobs(kay::JobSystem& jobs);
    ~JoltJobs() override;

    [[nodiscard]] int GetMaxConcurrency() const override;
    JobHandle CreateJob(const char* name, JPH::ColorArg color, const JobFunction& function,
                        JPH::uint32 dependencyCount) override;
    void CreateJobs(const char* name, JPH::ColorArg color, const JobFunction& function, JobHandle* jobs,
                    JPH::uint32 count, JPH::uint32 dependencyCount) override;

protected:
    void QueueJob(Job* job) override;
    void QueueJobs(Job** jobs, JPH::uint count) override;
    void FreeJob(Job* job) override;

private:
    // Whether a thread is inside JobSystem::submit, which runs the job at once when the queue of the thread
    // has no place for it. Jolt does not allow it: who queues a job is in the middle of another. Each thread
    // only touches its own.
    struct alignas(64) Submitting
    {
        bool now = false;
    };
    // A job of the engine, made once and submitted again each time with another job of Jolt.
    struct Slot
    {
        Slot();
        std::atomic<bool> taken = false;
        Job* job = nullptr; // written by who takes the slot, read by the thread that runs it
        const Submitting* submitting = nullptr; // m_submitting
        kay::Job work;
    };
    static constexpr u32 kSlots = 128;

    [[nodiscard]] Job* allocateJob(const char* name, JPH::ColorArg color, const JobFunction& function,
                                   JPH::uint32 dependencyCount);

    kay::JobSystem* m_jobs; // JobSystem alone is Jolt's here
    JPH::FixedSizeFreeList<Job> m_freeJobs;
    std::unique_ptr<Submitting[]> m_submitting; // by thread
    std::unique_ptr<Slot[]> m_slots;
    std::atomic<u32> m_nextSlot = 0;
};

} // namespace kay::physics
