// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/FixedStepClock.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"

namespace kay::game
{

inline constexpr f32 kFlySpeed = 3.0f;      // meters per second
inline constexpr f32 kFastFlySpeed = 12.0f; // while the action Fast is held

// What the player asks of a flying camera in one frame.
struct FlyCameraInput
{
    // Movement: x to the right, y up along the world's Y, z forward along the view direction (up or down too,
    // when the camera looks up or down). Each component from -1 to 1; a longer vector is shortened to length
    // 1, so moving diagonally is not faster.
    math::Vec3 move{0.0f};
    f32 yawDelta = 0.0f;   // radians; positive turns left
    f32 pitchDelta = 0.0f; // radians; positive looks up
    f32 speed = kFlySpeed; // meters per second at full movement
};

// The actions of a flying camera, in the context "camera" (content/input/default.json).
struct FlyCameraActions
{
    ActionContextId context{};
    ActionId move{};   // to the sides and forward
    ActionId ascend{}; // up, and down
    ActionId look{};
    ActionId fast{};
};
// A camera for debugging takes what it wants only after the contexts of the game.
inline constexpr i32 kFlyCameraPriority = -100;

// Adds them to `actions`, without bindings.
[[nodiscard]] FlyCameraActions addFlyCameraActions(ActionMap& actions);
// What they ask in this frame.
[[nodiscard]] FlyCameraInput flyCameraInput(const ActionMap& actions, const FlyCameraActions& camera);

// Flies a camera through the scene, for tools and debugging. It moves in fixed steps, as the game does, and
// is drawn between the last two; but it has a clock of its own, so that one can go around and look at a game
// that is paused or slowed down. It turns by all that the mouse has moved in the frame, without waiting for a
// step: a view that lags behind the hand is felt at once.
class FlyCamera
{
public:
    // Turns `camera`, then moves it for the time since the previous call. The pitch stops at
    // ±scene::kMaxPitch, so the view never turns upside down; the yaw stays within [-pi, pi]. The program can
    // move the camera on its own between two calls: the flight goes on from there.
    void update(scene::Camera& camera, const FlyCameraInput& input, u64 frameNanoseconds);

private:
    // A step costs nothing here, so the camera keeps its speed down to 10 frames per second. After a longer
    // stall (a window drag, a breakpoint) it does not jump away.
    static constexpr u32 kMaxSteps = 6;

    FixedStepClock m_clock{kMaxSteps};
    math::Vec3 m_previous{0.0f}; // before the last step
    math::Vec3 m_current{0.0f};  // after it
    math::Vec3 m_drawn{0.0f};    // where update has left the camera, between the two
};

} // namespace kay::game
