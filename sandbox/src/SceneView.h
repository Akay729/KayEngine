// SPDX-License-Identifier: MIT
// The bridge between scene and render, which do not know each other (ARCHITECTURE.md §3): every frame the
// sandbox copies what render draws out of the scene into a RenderView. A program of its own does the same;
// this file is the example, and the tests compile it too.
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"

namespace kay::sandbox
{

// What fillRenderView has left out, because it is in cells that the camera does not see.
struct HiddenFromView
{
    u32 instances = 0;
    u32 lights = 0;
    // Instances that the camera does not see either, but that are in the view for the shadow map alone
    // (render::RenderInstance::shadowOnly).
    u32 shadowOnly = 0;
};

// Fills `view` from `scene`: the camera, for a target whose width / height is `aspect`, with its exposure
// value; every mesh instance, with its world transform of the frame before (WorldTransform::previous);
// every light, with its position and direction in world space. World transforms are those of the last
// Scene::updateTransforms. The camera of the frame before is the program's
// (RenderCamera::previousClipFromWorld). The view is cleared first, and its lists keep their memory from
// frame to frame. The background and the time since the previous frame are the program's.
// With `visible`, updated for this camera, only what is in the cells that it sees, or in none: the instances,
// and the lights that reach those cells. The instances that a light casting a shadow reaches in the others
// stay too, for its shadow map alone: out of sight, they can stand between the light and what is seen.
HiddenFromView fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view,
                              const scene::VisibleCells* visible = nullptr);

// A light of the scene as render takes it: at the origin of its entity, whose world transform is `world`,
// shining along the entity's -Z axis.
[[nodiscard]] render::RenderLight renderLight(const assets::Light& light, const math::Mat4& world);

// The light the sandbox gives a scene that has none, so that it is not lit by the ambient light alone: a
// white directional light from above, with the illuminance of a room with its lamps on, in lux.
inline constexpr f32 kFallbackLightIlluminance = 200.0f;
// The unit vector it shines along: down, slanted toward -X and -Z, so that it lights the faces of the cube
// the sandbox starts looking at (+X, +Y, +Z) by different amounts.
[[nodiscard]] math::Vec3 fallbackLightDirection();

// Adds the fallback light to `scene` when it has no lights: a directional light on a new entity, named
// "Fallback light", turned so that its -Z axis points along fallbackLightDirection. Returns whether it added
// it; the scene's own lights replace it.
bool addFallbackLight(scene::Scene& scene);

// The lights of the sandbox's --lights, to measure the pass "Lighting" with a given number of lights: white
// point lights without a range, on a horizontal circle of kLightCircleRadius meters, kLightCircleIntensity
// candela in all, whatever their number: about 24 bulbs of 800 lumen.
inline constexpr f32 kLightCircleRadius = 0.5f;
inline constexpr f32 kLightCircleIntensity = 1500.0f;

// Adds `count` lights of the circle around `center`, each on an entity of its own: with the center where
// the camera starts, they light everything the camera sees there, the most work for the pass "Lighting".
void addLightCircle(scene::Scene& scene, const math::Vec3& center, u32 count);

} // namespace kay::sandbox
