// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"

namespace kay::physics
{

// The state that Jolt Physics keeps for the whole process: the types of shape it knows, its allocator, and
// where its messages and its asserts go, which are the engine's log and the engine's asserts. A program that
// uses physics makes one, before the first CollisionShape and PhysicsWorld, and destroys it after the last:
// one at a time, checked by an assert. ARCHITECTURE.md §8 says why this state is global.
class PhysicsLibrary
{
public:
    PhysicsLibrary();
    ~PhysicsLibrary();
    PhysicsLibrary(const PhysicsLibrary&) = delete;
    PhysicsLibrary& operator=(const PhysicsLibrary&) = delete;
    PhysicsLibrary(PhysicsLibrary&&) = delete;
    PhysicsLibrary& operator=(PhysicsLibrary&&) = delete;

    // The bytes that Jolt holds now, all of its worlds and shapes together, and how many times it has asked
    // for memory since the program started.
    [[nodiscard]] u64 memoryBytes() const;
    [[nodiscard]] u64 allocationCount() const;
};

} // namespace kay::physics
