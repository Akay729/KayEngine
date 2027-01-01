// SPDX-License-Identifier: MIT
#pragma once

// What lies under each texel of the lightmaps: the points of the level where the light is computed.

#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::bake
{

// A unit vector in 4 bytes, less than a hundredth of a degree away from the one it was made of: the
// octahedral encoding of shaders/common/gbuffer.slang, in two 16-bit SNORM values.
struct PackedNormal
{
    i16 x = 0;
    i16 y = 0;

    [[nodiscard]] bool operator==(const PackedNormal& other) const = default;
};

[[nodiscard]] PackedNormal packNormal(const math::Vec3& normal); // of any length but 0
[[nodiscard]] math::Vec3 unpackNormal(PackedNormal packed);

// A texel that the surface of a node touches, and the point of the surface that stands for it: the one under
// the center of the texel or, where the surface does not reach it, the centroid of the largest piece of a
// triangle inside the texel. 32 bytes: a page of 2048 x 2048 can have 4 million of them.
struct LightmapTexel
{
    math::Vec3 position{0.0f}; // in the world
    u32 node = assets::kNoIndex;
    PackedNormal normal; // in the world: interpolated between those of the vertices
    // In the world, of the triangle: on the side of its front face, also when the node is mirrored.
    PackedNormal geometricNormal;
    u16 page = 0; // the corner of the page is (0, 0), not that of the region of the node
    u16 x = 0;
    u16 y = 0;
    // How much of the texel the surface covers, 65535 for all of it; never 0.
    u16 coverage = 0;

    [[nodiscard]] f32 coveredFraction() const { return static_cast<f32>(coverage) / 65535.0f; }
    [[nodiscard]] bool operator==(const LightmapTexel& other) const = default;
};
static_assert(sizeof(LightmapTexel) == 32, "LightmapTexel must have no padding");

// The texels of a page: a range of LightmapGBuffer::texels.
struct LightmapPageTexels
{
    u32 first = 0;
    u32 count = 0;

    [[nodiscard]] bool operator==(const LightmapPageTexels& other) const = default;
};

struct LightmapGBuffer
{
    std::vector<LightmapTexel> texels;     // by page, then by y, then by x; each texel once
    std::vector<LightmapPageTexels> pages; // one for each page of the atlas
};

// Finds every texel that a surface touches, however little of it: a chart thinner than a texel has its texels
// too. `atlas` is the one that buildLightmapAtlas makes of `asset`. Only the full triangles count, not those
// of the levels of detail, and those without an area, on the lightmap or in space, add nothing. A node that
// its transform flattens has no texel, with a warning. With `jobs`, called from one of its threads, the work
// is split by mesh and then by node; the result is the same with any number of threads, and without
// (nullptr).
[[nodiscard]] LightmapGBuffer buildLightmapGBuffer(const LightmapAtlas& atlas,
                                                   const assets::SceneAsset& asset, JobSystem* jobs);

} // namespace kay::bake
