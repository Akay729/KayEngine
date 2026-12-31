// SPDX-License-Identifier: MIT
// The cameras of who walks, once per frame and after its steps. In first person the camera is where the eyes
// are (Character::eyes), and there is nothing else to do; in third person ThirdPersonCamera puts it behind
// them. They only need a point to look from, so they follow anything, not only a Character.
#pragma once

#include <optional>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Camera.h"

namespace kay::game
{

// Turns `camera` by `look`, radians to the right and up, as an action of type Look gives them. The pitch
// stops at ±scene::kMaxPitch, so the view never turns upside down; the yaw stays within [-pi, pi].
void turnCamera(scene::Camera& camera, const math::Vec2& look);

struct ThirdPersonView
{
    f32 distance = 2.5f;       // meters behind the eyes, along the view
    f32 height = 0.25f;        // above them
    f32 radius = 0.2f;         // that the camera keeps from the walls: more than its near plane shows
    f32 returnSeconds = 0.25f; // to go back most of the way, when what was behind it is no longer there
    // What it does not go through. Not the character, around which it turns.
    physics::LayerMask obstacles = physics::kSolidLayers.without(physics::CollisionLayer::Character);
};

// Keeps the camera behind who it follows, in the direction in which it looks. When a wall is in the way the
// camera comes closer at once, rather than show what is behind the wall, and goes back slowly.
class ThirdPersonCamera
{
public:
    // Puts `camera`, already turned, behind `eyes`, `seconds` after the last frame.
    void update(scene::Camera& camera, const math::Vec3& eyes, const physics::PhysicsWorld& physics,
                const ThirdPersonView& view, f32 seconds);
    // The next update puts it as far as it can be: when the view has just changed.
    void restart() { m_distance = -1.0f; }

private:
    std::optional<physics::CollisionShape> m_ball; // with the radius of the last view
    f32 m_ballRadius = 0.0f;
    f32 m_distance = -1.0f; // at the last frame; negative before the first
};

} // namespace kay::game
