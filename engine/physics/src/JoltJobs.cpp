// SPDX-License-Identifier: MIT
#include "JoltJobs.h"

#include "kay/core/Assert.h"

namespace kay::physics
{

JoltJobs::Slot::Slot()
    : work(
          [this](u32, u32, u32 thread)
          {
              Job* const current = job;
              // Does nothing if who waits for the barrier has run it in the meantime.
              if (!submitting[thread].now)
              {
                  current->Execute();
              }
              current->Release();
              // The slot can be taken again when `work` is done as well: QueueJob checks both.
              taken.store(false, std::memory_order_release);
          })
{
}

JoltJobs::JoltJobs(kay::JobSystem& jobs)
    : JPH::JobSystemWithBarrier(JPH::cMaxPhysicsBarriers), m_jobs(&jobs),
      m_submitting(std::make_unique<Submitting[]>(jobs.threadCount())),
      m_slots(jobs.threadCount() > 1 ? std::make_unique<Slot[]>(kSlots) : nullptr)
{
    if (m_slots != nullptr)
    {
        for (u32 index = 0; index < kSlots; ++index)
        {
            m_slots[index].submitting = m_submitting.get();
        }
    }
    m_freeJobs.Init(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsJobs);
}

JoltJobs::~JoltJobs()
{
    // Jobs that were run by who waited for them, and whose slot nobody has come to yet.
    if (m_slots != nullptr)
    {
        for (u32 index = 0; index < kSlots; ++index)
        {
            m_jobs->wait(m_slots[index].work);
        }
    }
}

int JoltJobs::GetMaxConcurrency() const
{
    return static_cast<int>(m_jobs->threadCount());
}

JPH::JobSystem::Job* JoltJobs::allocateJob(const char* name, JPH::ColorArg color, const JobFunction& function,
                                           JPH::uint32 dependencyCount)
{
    const JPH::uint32 index = m_freeJobs.ConstructObject(name, color, this, function, dependencyCount);
    if (index == JPH::FixedSizeFreeList<Job>::cInvalidObjectIndex)
    {
        panic("A step of the physics made more than {} jobs", JPH::cMaxPhysicsJobs);
    }
    return &m_freeJobs.Get(index);
}

JPH::JobHandle JoltJobs::CreateJob(const char* name, JPH::ColorArg color, const JobFunction& function,
                                   JPH::uint32 dependencyCount)
{
    Job* const job = allocateJob(name, color, function, dependencyCount);
    // Before the job is handed out: it may run and be freed at once.
    JobHandle handle(job);
    if (dependencyCount == 0)
    {
        QueueJob(job);
    }
    return handle;
}

void JoltJobs::CreateJobs(const char* name, JPH::ColorArg color, const JobFunction& function, JobHandle* jobs,
                          JPH::uint32 count, JPH::uint32 dependencyCount)
{
    for (JPH::uint32 index = 0; index < count; ++index)
    {
        jobs[index] = CreateJob(name, color, function, dependencyCount);
    }
}

void JoltJobs::QueueJob(Job* job)
{
    if (m_slots == nullptr)
    {
        return;
    }
    const u32 first = m_nextSlot.fetch_add(1, std::memory_order_relaxed);
    for (u32 offset = 0; offset < kSlots; ++offset)
    {
        Slot& slot = m_slots[(first + offset) % kSlots];
        bool expected = false;
        if (!slot.taken.compare_exchange_strong(expected, true, std::memory_order_acquire,
                                                std::memory_order_relaxed))
        {
            continue;
        }
        if (!slot.work.isDone())
        {
            // Its thread is leaving it.
            slot.taken.store(false, std::memory_order_release);
            continue;
        }
        job->AddRef();
        slot.job = job;
        bool& submitting = m_submitting[m_jobs->threadIndex()].now;
        submitting = true;
        m_jobs->submit(slot.work);
        submitting = false;
        return;
    }
}

void JoltJobs::QueueJobs(Job** jobs, JPH::uint count)
{
    for (JPH::uint index = 0; index < count; ++index)
    {
        QueueJob(jobs[index]);
    }
}

void JoltJobs::FreeJob(Job* job)
{
    m_freeJobs.DestructObject(job);
}

} // namespace kay::physics
