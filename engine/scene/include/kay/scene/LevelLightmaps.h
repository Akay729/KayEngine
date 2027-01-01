// SPDX-License-Identifier: MIT
#pragma once

// What of a level has a lightmap, and how fine: the same answer for kay-cook, which lays the meshes flat, and
// for kay-bake, which computes the light.

#include <map>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"

namespace kay::scene
{

struct Level;

// One for each node of the level: whether it stays where it is, because neither it nor what it goes with can
// be moved (LevelNode::mass).
[[nodiscard]] std::vector<bool> stillNodes(const Level& level);

// One for each node of the level: whether it has a lightmap. It does when it has a mesh, it is still, and its
// density is not 0.
[[nodiscard]] std::vector<bool> lightmapNodes(const Level& level);

// What the nodes that place a mesh ask of its layout on the lightmaps.
struct LightmapNeed
{
    // The texels for a length of 1 in the space of the mesh: the most that one of them asks for, with its
    // density and its scale, to a part in a thousand. All the nodes of a mesh have the same layout, so that
    // no one has less than it asks for.
    f32 texelsPerUnit = 0.0f;
    u32 maxSide = 0; // LevelLightmaps::pageSide

    [[nodiscard]] bool operator==(const LightmapNeed& other) const = default;
};

// Adds to `needs`, by the Guid of the mesh, what the nodes of `level` ask for. With the needs of another
// level there already, a mesh of both keeps the finest density and the smallest side.
void addLightmapNeeds(const Level& level, std::map<Guid, LightmapNeed>& needs);

} // namespace kay::scene
