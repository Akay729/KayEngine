// SPDX-License-Identifier: MIT
#pragma once

// What a PhysicsWorld is made of, for the files of this module that work in it.

#include "Impacts.h"
#include "Jolt.h"
#include "JoltJobs.h"
#include "LayerFilters.h"
#include "kay/core/Assert.h"
#include "kay/physics/PhysicsWorld.h"

namespace kay::physics
{

[[nodiscard]] inline JPH::BodyID toJolt(BodyId body)
{
    return JPH::BodyID(body.value);
}

[[nodiscard]] inline BodyId fromJolt(const JPH::BodyID& body)
{
    return {body.GetIndexAndSequenceNumber()};
}

struct PhysicsWorld::Impl
{
    Impl(JobSystem& jobSystem, const PhysicsWorldDesc& desc)
        : stepMemory(desc.stepMemoryBytes), jobs(jobSystem), impacts(desc.minImpactImpulse),
          gravity(desc.gravity)
    {
        system.Init(desc.maxBodies, 0, desc.maxBodyPairs, desc.maxContacts, treeOfLayer, layerTouchesTree,
                    layerTouchesLayer);
        system.SetGravity(physics::toJolt(desc.gravity));
        system.SetContactListener(&impacts);

        // Two bodies that move less than this in a step keep the points where they touched. Under a ball that
        // rolls the old point pushes it on: with Jolt's millimeter it never stops, at 6 cm/s. With this it
        // slows down until it is slow enough to fall asleep.
        constexpr f32 kSameContactsWithin = 0.0002f; // meters
        JPH::PhysicsSettings settings = system.GetPhysicsSettings();
        settings.mBodyPairCacheMaxDeltaPositionSq = kSameContactsWithin * kSameContactsWithin;
        system.SetPhysicsSettings(settings);
    }

    // Without locks: the header says who can call what together (PhysicsWorld).
    [[nodiscard]] JPH::BodyInterface& bodies() { return system.GetBodyInterfaceNoLock(); }
    [[nodiscard]] const JPH::Body& body(BodyId id) const
    {
        const JPH::Body* const body = system.GetBodyLockInterfaceNoLock().TryGetBody(toJolt(id));
        KAY_ASSERT_MSG(body != nullptr, "No body {:#x} in this world", id.value);
        return *body;
    }

    // Jolt keeps references to the three of them.
    TreeOfLayer treeOfLayer;
    LayerTouchesTree layerTouchesTree;
    LayerTouchesLayer layerTouchesLayer;
    JPH::TempAllocatorImplWithMallocFallback stepMemory;
    JoltJobs jobs;
    Impacts impacts; // the system has its address
    math::Vec3 gravity;
    JPH::PhysicsSystem system;
    f64 stepMilliseconds = 0.0;
    // What the steps have already complained about, so that the log says it once.
    JPH::EPhysicsUpdateError reported = JPH::EPhysicsUpdateError::None;
};

} // namespace kay::physics
