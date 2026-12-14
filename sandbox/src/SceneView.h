// SPDX-License-Identifier: MIT
// The bridge between scene and render, which do not know each other (ARCHITECTURE.md §3): every frame the
// sandbox copies what render draws out of the scene into a RenderView. A program of its own does the same;
// this file is the example, and the tests compile it too.
#pragma once

#include "kay/core/Types.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

// Fills `view` from `scene`: the camera, for a target whose width / height is `aspect`; every mesh instance;
// every light, with its position and direction in world space. World transforms are those of the last
// Scene::updateTransforms. The view is cleared first, and its lists keep their memory from frame to frame.
void fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view);

} // namespace kay::sandbox
