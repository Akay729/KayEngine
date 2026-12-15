// SPDX-License-Identifier: MIT
// The bridge between scene and render, which do not know each other (ARCHITECTURE.md §3): every frame the
// sandbox copies what render draws out of the scene into a RenderView. A program of its own does the same;
// this file is the example, and the tests compile it too.
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

// Fills `view` from `scene`: the camera, for a target whose width / height is `aspect`; every mesh instance;
// every light, with its position and direction in world space. World transforms are those of the last
// Scene::updateTransforms. The view is cleared first, and its lists keep their memory from frame to frame.
void fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view);

// The light the sandbox gives a scene that has none, so that it is not lit by the ambient light alone: a
// white directional light from above. Until the exposure of M5.4 the image reaches the screen as it is, 1
// being white, and its illuminance, in lux, suits that.
inline constexpr f32 kFallbackLightIlluminance = 2.5f;
// The unit vector it shines along: down, slanted toward -X and -Z, so that it lights the faces of the cube
// the sandbox starts looking at (+X, +Y, +Z) by different amounts.
[[nodiscard]] math::Vec3 fallbackLightDirection();

// Adds the fallback light to `scene` when it has no lights: a directional light on a new root node, named
// "Fallback light", turned so that its -Z axis points along fallbackLightDirection. Returns whether it added
// it; the scene's own lights replace it.
bool addFallbackLight(scene::Scene& scene);

// The lights of the sandbox's --lights, to measure the pass "Lighting" with a given number of lights: white
// point lights without a range, on a horizontal circle of kLightCircleRadius meters, kLightCircleIntensity
// candela in all.
inline constexpr f32 kLightCircleRadius = 0.5f;
inline constexpr f32 kLightCircleIntensity = 20.0f;

// Adds `count` lights of the circle around `center`, each on a root node of its own: with the center where
// the camera starts, they light everything the camera sees there, the most work for the pass "Lighting".
void addLightCircle(scene::Scene& scene, const math::Vec3& center, u32 count);

} // namespace kay::sandbox
