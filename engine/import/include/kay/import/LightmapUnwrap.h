// SPDX-License-Identifier: MIT
#pragma once

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"

namespace kay::import
{

// Goes up when unwrapLightmap makes something else of the same mesh: the layouts are then made again.
inline constexpr u32 kLightmapUnwrapVersion = 1;

struct LightmapUnwrapOptions
{
    // The texels that a length of 1 in the space of the mesh should take, more than 0: the density on the
    // surface times the scale of the instance.
    f32 texelsPerUnit = 0.0f;
    // The longest side that the layout can have, in texels, at most assets::kMaxLightmapSide. A mesh that
    // does not fit gets fewer texels than it asks for, with a warning.
    u32 maxSide = assets::kMaxLightmapSide;
};

// Where a layout comes from.
enum class LightmapLayoutSource : u8
{
    None,     // there is none
    File,     // the second uvs of the file (SceneMesh::secondUvs)
    Computed, // xatlas
};

// Lays the surface of `mesh` flat on a rectangle of texels (SceneMesh::lightmap). The second uvs of the file
// are good when they are a lightmap's: inside the unit square, with no piece over another, and with enough
// room between them for a filter at this size. Otherwise xatlas cuts the surface into charts, and the
// vertices along the cuts are there once for each side: the triangles are the same, in the same order, with
// the same corners.
//
// Call it before optimizeMesh, whose levels of detail must know where the cuts are. The same mesh and options
// always give the same result. None, after a warning, when the mesh has no surface to light.
LightmapLayoutSource unwrapLightmap(assets::SceneMesh& mesh, const LightmapUnwrapOptions& options);

// What can be wrong in a layout, counted in texels.
struct LightmapLayoutReport
{
    u32 charts = 0;  // pieces of the surface that do not touch on the layout
    u32 covered = 0; // texels with a triangle at their center
    u32 folded = 0;  // of these, those with two or more
    // Texels that a bilinear filter reads for two charts: the light of one would show on the other.
    u32 shared = 0;
};

// Looks at the layout that `mesh` has, as the lightmaps will read it. Its levels of detail do not count.
[[nodiscard]] LightmapLayoutReport checkLightmapLayout(const assets::SceneMesh& mesh);

} // namespace kay::import
