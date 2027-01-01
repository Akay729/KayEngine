// SPDX-License-Identifier: MIT
// What the sandbox shows with the debug drawing (render::DebugDraw): the boxes of the parts of the meshes,
// the frustum of the culling, the lights, the cells of a level, and what is solid. Chosen in the section
// "Debug" of the panel, or with --debug-draw.
#pragma once

#include <optional>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"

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
    // The cells of the level (scene::CellGraph) with their names, the one where the camera is in white and
    // those that it does not see in red, and the portals between them; around those that it looks through,
    // the rectangle of the image that they show (scene::VisibleCells).
    bool cells = false;
    // The collision shapes around the camera (kCollisionShapesDistance): blue what never moves, yellow what
    // the game moves, green what the physics moves, and cyan when it sleeps.
    bool collision = false;
    // The light probes around the camera (game::addProbeSpheres), for a level that kay-bake has lit. These
    // and the reflection probes are the only shapes that are objects of the frame, which main.cpp adds to it.
    bool probes = false;
    // The reflection probes, each a mirror where it was drawn from, and its box (game::addReflectionSpheres).
    bool reflections = false;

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
// How far from the eye the rectangles of the portals are drawn, in meters: before the walls, and beyond the
// near plane.
inline constexpr f32 kPortalRectDistance = 0.3f;

// The collision shapes are drawn within this distance from the camera along each axis, in meters, and up to
// this many triangles: with three lines each, they leave some of render::DebugDraw::kMaxLines to the others.
inline constexpr f32 kCollisionShapesDistance = 20.0f;
inline constexpr u32 kMaxCollisionTriangles = 60000;
// How much nearer than they are they are drawn, as a part of the distance from the eye: they cover the
// surfaces that they lie on, and stay in the same place in the image.
inline constexpr f32 kCollisionShapesPull = 0.02f;
// A body around the eye by at least this much is the one of who looks, and is not drawn.
inline constexpr f32 kEyeRadius = 0.01f; // meters

// The value of --debug-draw: names separated by commas, among boxes, culling, lights, cells, collision,
// probes and reflections, or all. nullopt for anything else.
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
    // The cells that are seen, and the view and projection they were found with; nullptr when nothing looks
    // for them.
    const scene::VisibleCells* visibleCells = nullptr;
    math::Mat4 visibleClipFromWorld{1.0f};
    const physics::PhysicsWorld* physics = nullptr;
};

// Adds to `draw`, for one frame, the shapes that `shapes` asks for.
void addDebugShapes(render::DebugDraw& draw, const DebugShapes& shapes, const DebugShapesFrame& frame);

// The parts of the shapes, for addDebugShapes and the tests: the box of each part of the meshes, colored by
// the frustum of `cullingClipFromWorld` (all green without one), the lights of `scene`, its cells, and the
// collision shapes around `eye`.
void addPartBoxes(render::DebugDraw& draw, const render::RenderView& view, const render::GpuAssets& assets,
                  const std::optional<math::Mat4>& cullingClipFromWorld);
void addLightShapes(render::DebugDraw& draw, const scene::Scene& scene);
void addCellShapes(render::DebugDraw& draw, const scene::Scene& scene,
                   const scene::VisibleCells* visible = nullptr);
void addPortalRects(render::DebugDraw& draw, const scene::VisibleCells& visible,
                    const math::Mat4& clipFromWorld, f32 nearPlane);
void addCollisionShapes(render::DebugDraw& draw, const physics::PhysicsWorld& physics, const math::Vec3& eye);

// The box of the mesh of `entity`, turned as it is, in white: nothing without a mesh.
void addHighlight(render::DebugDraw& draw, const scene::World& world, scene::Entity entity);

// The section "Debug" of the debug panel, within its window: a box for each shape.
void drawDebugShapesSection(DebugShapes& shapes);

} // namespace kay::sandbox
