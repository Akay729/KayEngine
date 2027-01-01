// SPDX-License-Identifier: MIT
#pragma once

#include <optional>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/DebugDraw.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

class LevelScene;
class Selection;

// A half line: what is under a point of the image.
struct Ray
{
    math::Vec3 origin{0.0f};
    math::Vec3 direction{0.0f, 0.0f, -1.0f}; // of unit length
};

// The one under `pixel`, in pixels from the top left corner of an image of `size` that `camera` sees.
[[nodiscard]] Ray rayThrough(const scene::Camera& camera, const math::Vec2& pixel, platform::Extent2D size);

// Draws what shows where the nodes without a mesh are: a small shape for a light, which tells its kind and
// its color, for the place where who plays starts, and for an empty node. `scene` shows `level`.
void addMarkers(render::DebugDraw& draw, const scene::Level& level, const LevelScene& scene);
// Draws what is chosen: the boxes of the meshes, yellow for the active node, and how far the lights reach.
void addSelection(render::DebugDraw& draw, const scene::Level& level, const LevelScene& scene,
                  const Selection& selection);

// The node without a mesh whose marker is on the way of `ray`, the nearest one if they are many; nullopt when
// none is, or when it is farther than `limit`, where a mesh hides it. Far away the marker is as wide as a few
// pixels, `pixelAngle` being the radians that one takes.
[[nodiscard]] std::optional<u32> findMarker(const scene::Level& level, const LevelScene& scene,
                                            const Ray& ray, f32 pixelAngle, f32 limit);

// Around what is chosen and all that goes with it, meshes and markers; empty when nothing is chosen.
[[nodiscard]] math::Aabb selectionBounds(const scene::Level& level, const LevelScene& scene,
                                         const Selection& selection);

} // namespace kay::editor
