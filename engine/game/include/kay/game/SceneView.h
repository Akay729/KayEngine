// SPDX-License-Identifier: MIT
// The bridge between scene and render, which do not know each other (ARCHITECTURE.md §3): every frame the
// program copies what render draws out of the scene into a RenderView.
#pragma once

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"

namespace kay::game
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
// value; every mesh instance, with its world transform of the frame before (WorldTransform::previous) and the
// index of its entity (Entity::index) as its id;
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

} // namespace kay::game
