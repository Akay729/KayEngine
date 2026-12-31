// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::game
{

// How the mouse and the sticks feel: the player's choice.
struct InputSettings
{
    f32 mouseSensitivity = 1.0f; // of the view: 1 turns by kLookRadiansPerPixel
    f32 stickSensitivity = 1.0f; // of the view: 1 turns by kLookRadiansPerSecond, with the stick all the way
    bool invertMouseY = false;   // pushing the mouse away looks down
    bool invertStickY = false;
    // The part of the way of a stick, from the center, that counts as nothing. A worn stick wants more.
    f32 stickDeadZone = 0.15f;
    // A stick turns the view by its deflection to this power: above 1, the first half of the way is for
    // aiming and the rest for turning around. Walking follows the stick as it is.
    f32 stickCurve = 2.0f;
};
inline constexpr f32 kMinSensitivity = 0.1f;
inline constexpr f32 kMaxSensitivity = 10.0f;
inline constexpr f32 kMaxStickDeadZone = 0.5f;
inline constexpr f32 kMinStickCurve = 1.0f;
inline constexpr f32 kMaxStickCurve = 4.0f;

inline constexpr f32 kLookRadiansPerPixel = 0.0025f; // about 0.14 degrees
inline constexpr f32 kLookRadiansPerSecond = math::kPi;

// The last part of the way of a stick, which counts as all of it: few sticks reach 1 in every direction.
inline constexpr f32 kStickOuterZone = 0.05f;
// The first part of the way of a trigger, which counts as nothing.
inline constexpr f32 kTriggerDeadZone = 0.05f;

// The position of a stick without its dead zone, in the same direction: 0 inside the zone, growing from 0 at
// its edge, and at most 1 long. A dead zone for each axis on its own would pull the small movements towards
// the four main directions.
[[nodiscard]] math::Vec2 withoutDeadZone(const math::Vec2& stick, f32 deadZone);

// The same direction, with the length to the power of `curve`.
[[nodiscard]] math::Vec2 withCurve(const math::Vec2& deflection, f32 curve);

} // namespace kay::game
