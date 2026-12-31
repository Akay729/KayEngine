// SPDX-License-Identifier: MIT
#include "Impacts.h"

#include <algorithm>

#include "ShapeImpl.h"
#include "WorldImpl.h"

namespace kay::physics
{
namespace
{

// Slower than this nothing is a hit, in m/s: most of the contacts of a step stop here, before the estimate of
// the impulse, which costs.
constexpr f32 kMinSpeed = 0.2f;
// From this speed on Jolt makes a body bounce: PhysicsSettings::mMinVelocityForRestitution.
constexpr f32 kMinBounceSpeed = 1.0f;
// Enough for a sound: the solver uses ten.
constexpr u32 kEstimateIterations = 2;

[[nodiscard]] bool isSamePair(const Impact& a, const Impact& b)
{
    return a.bodies == b.bodies;
}

} // namespace

Impacts::Impacts(f32 minImpulse) : m_minImpulse(minImpulse)
{
    m_list.reserve(PhysicsWorld::kMaxImpacts);
}

void Impacts::OnContactAdded(const JPH::Body& first, const JPH::Body& second,
                             const JPH::ContactManifold& manifold, JPH::ContactSettings& settings)
{
    const u32 points = manifold.mRelativeContactPointsOn1.size();
    if (settings.mIsSensor || points == 0)
    {
        return;
    }
    JPH::Vec3 middle = JPH::Vec3::sZero();
    for (const JPH::Vec3& point : manifold.mRelativeContactPointsOn1)
    {
        middle += point;
    }
    const JPH::RVec3 position = manifold.mBaseOffset + middle / static_cast<f32>(points);
    const f32 speed = (first.GetPointVelocity(position) - second.GetPointVelocity(position))
                          .Dot(manifold.mWorldSpaceNormal);
    if (speed < kMinSpeed)
    {
        return;
    }
    JPH::CollisionEstimationResult result;
    JPH::EstimateCollisionResponse(first, second, manifold, result, settings, kMinBounceSpeed,
                                   kEstimateIterations);
    Impact impact;
    for (const f32 impulse : result.mContactImpulse)
    {
        impact.impulse += impulse;
    }
    if (impact.impulse < m_minImpulse)
    {
        return;
    }
    impact.bodies = {fromJolt(first.GetID()), fromJolt(second.GetID())};
    impact.userData = {first.GetUserData(), second.GetUserData()};
    impact.surfaces = {surfaceOf(*first.GetShape(), manifold.mSubShapeID1),
                       surfaceOf(*second.GetShape(), manifold.mSubShapeID2)};
    impact.position = fromJolt(position);
    impact.normal = fromJolt(manifold.mWorldSpaceNormal);
    impact.speed = speed;

    // A crate that lands on two triangles of the floor hits it twice: the harder one tells enough.
    const std::scoped_lock lock(m_mutex);
    const auto same =
        std::ranges::find_if(m_list, [&impact](const Impact& other) { return isSamePair(impact, other); });
    if (same == m_list.end())
    {
        if (m_list.size() < PhysicsWorld::kMaxImpacts)
        {
            m_list.push_back(impact);
        }
    }
    else if (impact.impulse > same->impulse)
    {
        *same = impact;
    }
}

void Impacts::sort()
{
    std::ranges::sort(m_list,
                      [](const Impact& a, const Impact& b)
                      {
                          return a.bodies[0].value != b.bodies[0].value
                                     ? a.bodies[0].value < b.bodies[0].value
                                     : a.bodies[1].value < b.bodies[1].value;
                      });
}

} // namespace kay::physics
