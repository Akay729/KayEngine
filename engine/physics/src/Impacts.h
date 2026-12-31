// SPDX-License-Identifier: MIT
#pragma once

#include <mutex>
#include <span>
#include <vector>

#include "Jolt.h"
#include "kay/physics/PhysicsWorld.h"

namespace kay::physics
{

// Collects the hits of a step (PhysicsWorld::impacts), which Jolt tells from the threads that find them.
class Impacts final : public JPH::ContactListener
{
public:
    explicit Impacts(f32 minImpulse);

    void OnContactAdded(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold,
                        JPH::ContactSettings& settings) override;

    // Before a step.
    void clear() { m_list.clear(); }
    // After it: the threads leave them in any order.
    void sort();
    [[nodiscard]] std::span<const Impact> list() const { return m_list; }

private:
    f32 m_minImpulse;
    std::mutex m_mutex;
    std::vector<Impact> m_list; // it has room for all of them from the start
};

} // namespace kay::physics
