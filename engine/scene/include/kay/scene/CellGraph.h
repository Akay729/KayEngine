// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <span>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::scene
{

// "None", for the numbers of the cells.
inline constexpr u32 kNoCell = assets::kNoIndex;

// How deep into a cell the box of an object has to go to be in it, in meters: the walls of a room touch the
// cell of the next one without being in there. A thinner object is in the cell of its middle.
inline constexpr f32 kCellMargin = 0.01f;

// The rooms of a level and the openings between them: what says which parts of the world can be seen from
// where. A cell is a convex volume, a portal a convex polygon between two of them (assets::Cell, Portal).
// They stay where they are put. Cells have the numbers they were added with, from 0. Cells that touch leave
// no gap for a point to fall into: within a millimeter both have it.
class CellGraph
{
public:
    // An edge of the volume of a cell, from one end to the other.
    using Edge = std::array<math::Vec3, 2>;

    // Adds the cells of a level and the portals between them, placed by `world`. Returns the number of the
    // first.
    u32 add(std::span<const assets::Cell> cells, std::span<const assets::Portal> portals,
            const math::Mat4& world = math::Mat4(1.0f));

    [[nodiscard]] bool isEmpty() const { return m_cells.empty(); }
    [[nodiscard]] std::span<const assets::Cell> cells() const { return m_cells; }
    [[nodiscard]] std::span<const assets::Portal> portals() const { return m_portals; }
    // The portals of a cell, as indices into portals().
    [[nodiscard]] std::span<const u32> portalsOf(u32 cell) const;
    // For the debug drawing and for tools.
    [[nodiscard]] std::span<const Edge> edgesOf(u32 cell) const;

    // The cell where `point` is, the first one when it is on the border of more; kNoCell when it is in none.
    [[nodiscard]] u32 cellAt(const math::Vec3& point) const;
    // Puts in `cells`, in order, those that the volume is in, perhaps with one more that it only gets close
    // to. The box counts from kCellMargin on. None for an empty box.
    void findCells(const math::Aabb& box, std::vector<u32>& cells) const;
    void findCells(const math::Sphere& sphere, std::vector<u32>& cells) const;

    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Links
    {
        std::vector<u32> portals;
        std::vector<Edge> edges;
    };

    std::vector<assets::Cell> m_cells;
    std::vector<assets::Portal> m_portals;
    std::vector<Links> m_links; // one for each cell
};

} // namespace kay::scene
