// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::scene
{

// How far the camera can look up or down: short of the vertical, where yaw would lose its meaning.
inline constexpr f32 kMaxPitch = math::radians(89.0f);

// A perspective camera: a position and a direction given by yaw and pitch, without roll. With yaw and pitch
// at 0 it looks along -Z, with +X to its right and +Y up (ARCHITECTURE.md §4). Aperture, shutter time and ISO
// are those of a real camera, and only set how bright the image is (ev100): the aperture does not blur what
// is out of focus, nor the shutter what moves.
struct Camera
{
    math::Vec3 position{0.0f}; // meters
    f32 yaw = 0.0f;            // radians around +Y; positive turns left (counter-clockwise seen from above)
    f32 pitch = 0.0f;          // radians; positive looks up, within ±kMaxPitch
    f32 verticalFov = math::radians(60.0f);
    f32 nearPlane = 0.1f; // meters; the far plane is at infinity
    // The defaults are those of a photograph taken indoors with the lamps on. All three are above 0.
    f32 aperture = 2.8f;            // the f-number N of f/N: twice as large lets in a quarter of the light
    f32 shutterTime = 1.0f / 60.0f; // seconds
    f32 iso = 800.0f;               // the sensitivity of the sensor: 100 is the one EV100 refers to

    // Unit vector in the direction the camera looks.
    [[nodiscard]] math::Vec3 forward() const;
    // Unit vector to the camera's right: horizontal, since the camera never rolls.
    [[nodiscard]] math::Vec3 right() const;
    // Turns the camera towards `target` (pitch kept within ±kMaxPitch). Nothing changes when the target is
    // the camera's position.
    void lookAt(const math::Vec3& target);

    // From world space to the camera's space, where it looks along -Z.
    [[nodiscard]] math::Mat4 viewMatrix() const;
    // Reversed Z with the far plane at infinity (math::perspectiveReverseZ); `aspect` is width / height.
    [[nodiscard]] math::Mat4 projectionMatrix(f32 aspect) const;

    // The exposure value at ISO 100 of aperture, shutter time and ISO: log2(N² / t × 100 / S). One more
    // halves the brightness of the image. 5.9 with the defaults; 15 for a sunny day, f/16 at 1/125 s and ISO
    // 100.
    [[nodiscard]] f32 ev100() const;
};

// What the player asks of a flying camera in one frame, already translated from keys and mouse by the
// program: scene does not know platform.
struct FlyCameraInput
{
    // Movement: x to the right, y up along the world's Y, z forward along the view direction (up or down too,
    // when the camera looks up or down). Each component from -1 to 1; a longer vector is shortened to length
    // 1, so moving diagonally is not faster.
    math::Vec3 move{0.0f};
    f32 yawDelta = 0.0f;   // radians; positive turns left
    f32 pitchDelta = 0.0f; // radians; positive looks up
    f32 speed = 3.0f;      // meters per second at full movement
};

// Turns the camera, then moves it for `deltaSeconds`. The pitch stops at ±kMaxPitch, so the view never turns
// upside down; the yaw stays within [-pi, pi].
void applyFlyInput(Camera& camera, const FlyCameraInput& input, f32 deltaSeconds);

} // namespace kay::scene
