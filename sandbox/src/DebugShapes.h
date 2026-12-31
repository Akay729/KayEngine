// SPDX-License-Identifier: MIT
// What the sandbox shows with the debug drawing (render::DebugDraw): the boxes of the parts of the meshes,
// the frustum of the culling, the lights, and the cells of a level. Chosen in the section "Debug" of the
// panel, or with
// --debug-draw.
#pragma once

#include <optional>
#include <string_view>

#include "kay/math/Math.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

struct DebugShapes
{
    // The box of every part of the meshes in the world, the one the frustum culling tests: green when the
    // pass "GBuffer" draws the part, red when the culling leaves it out.
    bool boxes = false;
    // The frustum of the culling, while "Freeze its view" (RenderSettings::freezeCulling) holds it.
    bool culling = false;
    // The lights: a small sphere where they are, the sphere of their range, the cone of a spot, an arrow
    // along a directional light, and their names.
    bool lights = false;
    // The cells of the level (scene::CellGraph) with their names, the one where the camera is in white, and
    // the portals between them.
    bool cells = false;

    friend bool operator==(const DebugShapes&, const DebugShapes&) = default;
};

// How far DebugShapes::culling draws the frustum, which has no far plane, and the side of a spot light's cone
// or the length of a directional light's arrow when the light has no range. In meters.
inline constexpr f32 kCullingFrustumLength = 15.0f;
inline constexpr f32 kLightShapeLength = 1.5f;
// How far the frustum of the shadow map reaches along the light's axis, in meters.
inline constexpr f32 kShadowFrustumLength = 3.0f;

// How far inside a cell its corners are drawn, in meters: on its border the walls would hide the edges.
inline constexpr f32 kCellInset = 0.35f;

// The value of --debug-draw: names separated by commas, among boxes, culling, lights and cells, or all.
// nullopt for anything else.
[[nodiscard]] std::optional<DebugShapes> parseDebugShapes(std::string_view list);

// The shapes of one frame. `cullingClipFromWorld` is the view and projection of the camera whose frustum the
// culling compares the parts with, nullopt when the culling is off; `frozen` says whether
// RenderSettings::freezeCulling holds it. The boxes are those of the meshes of `assets` placed by `view`; the
// lights and their names come from `scene`.
struct DebugShapesFrame
{
    const render::RenderView* view = nullptr;
    const render::GpuAssets* assets = nullptr;
    const scene::Scene* scene = nullptr;
    std::optional<math::Mat4> cullingClipFromWorld;
    bool frozen = false;
    // render::Renderer::shadowClipFromWorld: with the lights, the frustum of the shadow map, in yellow.
    std::optional<math::Mat4> shadowClipFromWorld;
};

// Adds to `draw`, for one frame, the shapes that `shapes` asks for.
void addDebugShapes(render::DebugDraw& draw, const DebugShapes& shapes, const DebugShapesFrame& frame);

// The parts of the shapes, for addDebugShapes and the tests: the box of each part of the meshes, colored by
// the frustum of `cullingClipFromWorld` (all green without one), the lights of `scene`, and its cells.
void addPartBoxes(render::DebugDraw& draw, const render::RenderView& view, const render::GpuAssets& assets,
                  const std::optional<math::Mat4>& cullingClipFromWorld);
void addLightShapes(render::DebugDraw& draw, const scene::Scene& scene);
void addCellShapes(render::DebugDraw& draw, const scene::Scene& scene);

// The section "Debug" of the debug panel, within its window: a box for each shape.
void drawDebugShapesSection(DebugShapes& shapes);

} // namespace kay::sandbox
