// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/CellGraph.h"

namespace kay::scene
{

// How close to a cell the eye has to be to look around as if it were in it, in meters: on a threshold it is
// in both rooms, and the portal, seen edge-on, would hide the other one.
inline constexpr f32 kEyeMargin = 0.05f;

// A rectangle of the image, in the coordinates of clip space: the whole image goes from -1 to 1.
struct ScreenRect
{
    math::Vec2 min{1.0f};
    math::Vec2 max{-1.0f}; // less than min: the empty rectangle

    [[nodiscard]] static ScreenRect whole() { return {math::Vec2(-1.0f), math::Vec2(1.0f)}; }

    [[nodiscard]] bool isEmpty() const { return min.x >= max.x || min.y >= max.y; }
    [[nodiscard]] bool contains(const ScreenRect& other) const;
    // The smallest one with both.
    void merge(const ScreenRect& other);
    // What both have: an empty one when they do not touch.
    [[nodiscard]] ScreenRect intersection(const ScreenRect& other) const;
};

// The cells of a level that can be seen from a point: the one where the eye is, those that its portals show
// in the image, those that their portals show through them, and so on (Luebke and Georges, "Portals and
// Mirrors", 1995). Nothing else has to be drawn.
//
//     visible.update(scene.cells(), camera.position, projection * view); // every frame
//     if (visible.isVisible(instance.cells())) { ... }
//
// It never leaves out what can be seen; it may keep something that cannot, because it works with rectangles
// around the portals. It allocates only while its lists grow.
class VisibleCells
{
public:
    // A portal that the eye looks through, for the debug drawing.
    struct SeenPortal
    {
        u32 portal = 0;  // index into CellGraph::portals()
        ScreenRect rect; // where it is in the image, within what the portals before it show
    };

    // Finds the cells that are seen from `eye` with the view and projection `clipFromWorld`. From outside of
    // every cell, and in a level without cells, everything is.
    void update(const CellGraph& graph, const math::Vec3& eye, const math::Mat4& clipFromWorld);

    // Everything is visible, whatever its cells, and nothing is known of the level: as before the first
    // update.
    void showEverything();
    [[nodiscard]] bool showsEverything() const { return m_everything; }

    [[nodiscard]] bool isVisible(u32 cell) const;
    // For something that is in `cells` (MeshInstance::cells, LightSource::cells): true when one of them is
    // visible, and for an empty list, which means everywhere.
    [[nodiscard]] bool isVisible(std::span<const u32> cells) const;
    // The part of the image where the cell is seen: empty when it is not.
    [[nodiscard]] ScreenRect rectOf(u32 cell) const;
    // Of the last update: how many cells are visible, and how many there were. 0 after showEverything.
    [[nodiscard]] u32 count() const { return m_count; }
    [[nodiscard]] u32 cellCount() const { return static_cast<u32>(m_rects.size()); }
    [[nodiscard]] std::span<const SeenPortal> portals() const { return m_portals; }

private:
    bool m_everything = true;
    u32 m_count = 0;
    std::vector<ScreenRect> m_rects; // one for each cell
    std::vector<SeenPortal> m_portals;
    std::vector<u32> m_queue; // cells whose rectangle has grown: their portals are to be looked at
};

// The rectangle around what the image shows of a flat polygon, a portal: empty when it is all behind the eye
// or out of the image.
[[nodiscard]] ScreenRect projectPolygon(std::span<const math::Vec3> corners, const math::Mat4& clipFromWorld);

} // namespace kay::scene
