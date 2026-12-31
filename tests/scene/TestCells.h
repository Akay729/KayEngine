// SPDX-License-Identifier: MIT
// Small levels for the tests of the cells: rooms that are boxes, and doors between them.
#pragma once

#include <string>
#include <utility>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::tests
{

// A cell with the shape of a box.
[[nodiscard]] inline assets::Cell boxCell(std::string name, const math::Vec3& min, const math::Vec3& max)
{
    assets::Cell cell;
    cell.name = std::move(name);
    cell.bounds = math::Aabb{min, max};
    for (int axis = 0; axis < 3; ++axis)
    {
        math::Vec3 normal(0.0f);
        normal[axis] = 1.0f;
        cell.planes.push_back({normal, -min[axis]});
        cell.planes.push_back({-normal, max[axis]});
    }
    return cell;
}

// A door 1 meter wide and 2 high, on the floor, in a wall at `x`, from `z` on.
inline void addDoorAcrossX(assets::SceneAsset& level, u32 from, u32 to, f32 x, f32 z)
{
    assets::Portal& portal = level.portals.emplace_back();
    portal.name = level.cells[from].name + "." + level.cells[to].name;
    portal.cells = {from, to};
    portal.corners = {{x, 0.0f, z}, {x, 0.0f, z + 1.0f}, {x, 2.0f, z + 1.0f}, {x, 2.0f, z}};
}

// The same in a wall at `z`, from `x` on.
inline void addDoorAcrossZ(assets::SceneAsset& level, u32 from, u32 to, f32 x, f32 z)
{
    assets::Portal& portal = level.portals.emplace_back();
    portal.name = level.cells[from].name + "." + level.cells[to].name;
    portal.cells = {from, to};
    portal.corners = {{x, 0.0f, z}, {x + 1.0f, 0.0f, z}, {x + 1.0f, 2.0f, z}, {x, 2.0f, z}};
}

// Three rooms of 4 x 3 x 4 meters in a row along X, the last one half a meter past the wall of the second,
// with a door between each and the next, one in front of the other.
[[nodiscard]] inline assets::SceneAsset threeRooms()
{
    using math::Vec3;
    assets::SceneAsset level;
    level.cells = {boxCell("a", Vec3(0.0f), Vec3(4.0f, 3.0f, 4.0f)),
                   boxCell("b", Vec3(4.0f, 0.0f, 0.0f), Vec3(8.0f, 3.0f, 4.0f)),
                   boxCell("c", Vec3(8.5f, 0.0f, 0.0f), Vec3(12.5f, 3.0f, 4.0f))};
    addDoorAcrossX(level, 0, 1, 4.0f, 1.0f);
    addDoorAcrossX(level, 1, 2, 8.0f, 1.0f);
    return level;
}

// Four rooms of 4 x 3 x 4 meters around a point, each with a door to the next: a ring.
[[nodiscard]] inline assets::SceneAsset ringOfRooms()
{
    using math::Vec3;
    assets::SceneAsset level;
    level.cells = {boxCell("a", Vec3(0.0f), Vec3(4.0f, 3.0f, 4.0f)),
                   boxCell("b", Vec3(4.0f, 0.0f, 0.0f), Vec3(8.0f, 3.0f, 4.0f)),
                   boxCell("c", Vec3(4.0f, 0.0f, 4.0f), Vec3(8.0f, 3.0f, 8.0f)),
                   boxCell("d", Vec3(0.0f, 0.0f, 4.0f), Vec3(4.0f, 3.0f, 8.0f))};
    addDoorAcrossX(level, 0, 1, 4.0f, 2.5f);
    addDoorAcrossZ(level, 1, 2, 4.5f, 4.0f);
    addDoorAcrossX(level, 2, 3, 4.0f, 4.5f);
    addDoorAcrossZ(level, 3, 0, 2.5f, 4.0f);
    return level;
}

} // namespace kay::tests
