// SPDX-License-Identifier: MIT
#include "kay/game/CharacterCameras.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "kay/core/Profile.h"

namespace kay::game
{

void turnCamera(scene::Camera& camera, const math::Vec2& look)
{
    camera.yaw = std::remainder(camera.yaw - look.x, 2.0f * math::kPi); // it grows to the left
    camera.pitch = std::clamp(camera.pitch + look.y, -scene::kMaxPitch, scene::kMaxPitch);
}

void ThirdPersonCamera::update(scene::Camera& camera, const math::Vec3& eyes,
                               const physics::PhysicsWorld& physics, const ThirdPersonView& view, f32 seconds)
{
    KAY_PROFILE_ZONE("Third person camera");
    if (!m_ball || m_ballRadius != view.radius)
    {
        m_ball = physics::CollisionShape::sphere(view.radius);
        m_ballRadius = view.radius;
    }
    const auto room = [&](const math::Vec3& from, const math::Vec3& direction, f32 distance)
    {
        const std::optional<physics::QueryHit> hit =
            physics.sweep(*m_ball, {from}, direction, distance, view.obstacles);
        return hit ? hit->distance : distance;
    };
    const math::Vec3 up(0.0f, 1.0f, 0.0f);
    const math::Vec3 center = eyes + up * room(eyes, up, view.height);
    const f32 most = room(center, -camera.forward(), view.distance);
    if (m_distance < 0.0f || m_distance > most)
    {
        m_distance = most;
    }
    else
    {
        m_distance = most + (m_distance - most) * std::exp(-seconds / (0.5f * view.returnSeconds));
    }
    camera.position = center - camera.forward() * m_distance;
}

} // namespace kay::game
