// SPDX-License-Identifier: MIT
#pragma once

// Where the layout of a mesh cuts a surface that is whole, the two sides of the cut lie in two places of the
// page, and the light of their texels is not the same: on the surface it shows as a line, a seam.

#include <array>
#include <span>
#include <vector>

#include "kay/bake/LightmapImage.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::assets
{
struct SceneAsset;
} // namespace kay::assets

namespace kay::bake
{

struct LightmapAtlas;

// An edge of a mesh that is in two places of a page.
struct LightmapSeam
{
    // Its ends, in texels from the corner of the page. The ends of the two sides are in the same order.
    struct Side
    {
        math::Vec2 from{0.0f};
        math::Vec2 to{0.0f};
    };
    std::array<Side, 2> sides;
};

// The seams of each page of the atlas that buildLightmapAtlas makes of `asset`. An edge where the surface
// bends sharply is not one, as the corner of a box: the normals of its vertices differ on the two sides, and
// so does the light. Two edges that are in the same place only in part are not found.
[[nodiscard]] std::vector<std::vector<LightmapSeam>> findLightmapSeams(const LightmapAtlas& atlas,
                                                                       const assets::SceneAsset& asset);

// Changes the texels along the seams, as little as it takes for the filter of the GPU to read the same light
// and the same direction on the two sides. After fillLightmap: the texels around the charts count too, and
// change more easily than those that are Lit, which have a light of their own.
void closeLightmapSeams(LightmapImage& image, std::span<const LightmapSeam> seams);

// How far the two sides of the seams are from each other.
struct SeamDifference
{
    f32 average = 0.0f;  // in lux, along all of their length
    f32 relative = 0.0f; // the average as a part of the light that is there
};
[[nodiscard]] SeamDifference measureLightmapSeams(const LightmapImage& image,
                                                  std::span<const LightmapSeam> seams);

} // namespace kay::bake
