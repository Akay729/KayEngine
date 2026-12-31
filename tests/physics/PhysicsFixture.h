// SPDX-License-Identifier: MIT
#pragma once

#include <doctest/doctest.h>

#include "kay/core/JobSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/physics/PhysicsWorld.h"

namespace kay::tests
{

// What a test of the physics needs: Jolt's state, the threads and a world.
struct PhysicsFixture
{
    explicit PhysicsFixture(u32 threadCount = 0, const physics::PhysicsWorldDesc& desc = {})
        : jobs(createJobs(threadCount)), world(jobs, desc)
    {
    }

    static JobSystem createJobs(u32 threadCount)
    {
        JobSystemDesc desc;
        desc.threadCount = threadCount;
        std::optional<JobSystem> jobs = JobSystem::create(desc);
        REQUIRE(jobs.has_value());
        return std::move(*jobs);
    }

    // A slab of 20 by 20 meters whose top is at y = 0.
    physics::BodyId addFloor()
    {
        physics::BodyDesc desc;
        desc.shape = physics::CollisionShape::box({10.0f, 0.5f, 10.0f});
        desc.pose.position = {0.0f, -0.5f, 0.0f};
        return world.createBody(desc);
    }
    // A dynamic cube with sides of 1 meter.
    physics::BodyId addCube(const math::Vec3& position)
    {
        physics::BodyDesc desc;
        desc.shape = physics::CollisionShape::box(math::Vec3(0.5f));
        desc.pose.position = position;
        desc.motion = physics::BodyMotion::Dynamic;
        desc.layer = physics::CollisionLayer::Dynamic;
        return world.createBody(desc);
    }
    void step(u32 count)
    {
        for (u32 index = 0; index < count; ++index)
        {
            world.step(1.0f / 60.0f);
        }
    }

    physics::PhysicsLibrary library;
    JobSystem jobs;
    physics::PhysicsWorld world;
};

} // namespace kay::tests
