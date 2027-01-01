// SPDX-License-Identifier: MIT
#pragma once

// Where the lightmap of each instance goes: the pages of the atlas, and a rectangle in one of them for every
// node that has a lightmap.

#include <optional>
#include <span>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"

namespace kay::scene
{
struct Level;
} // namespace kay::scene

namespace kay::bake
{

// The corners of the regions and the sides of the pages are multiples of it: the side, in texels, of the
// blocks that the lightmaps are compressed in, so that two instances never share one.
inline constexpr u32 kLightmapBlockSide = 4;

// Of a rectangle or of a page, in texels.
struct LightmapSize
{
    u32 width = 0;
    u32 height = 0;

    [[nodiscard]] bool operator==(const LightmapSize& other) const = default;
};

// The place of a rectangle in the pages, in texels from the top left corner of its page.
struct LightmapRegion
{
    u32 page = assets::kNoIndex; // into LightmapAtlas::pages; kNoIndex: it has no place
    u32 x = 0;
    u32 y = 0;
    u32 width = 0; // as they were asked for
    u32 height = 0;

    [[nodiscard]] bool isValid() const { return page != assets::kNoIndex; }
    [[nodiscard]] bool operator==(const LightmapRegion& other) const = default;
};

struct LightmapAtlas
{
    std::vector<LightmapSize> pages;     // each as large as what it holds
    std::vector<LightmapRegion> regions; // one for each of what was asked for, in the same order

    [[nodiscard]] bool operator==(const LightmapAtlas& other) const = default;
};

// Places the rectangles in as few pages as it can, each with sides of at most `pageSide` texels, a multiple
// of kLightmapBlockSide. They never overlap, and two that touch have no free texel between them: the layouts
// of the meshes have their own all around. A rectangle without an area gets no place. The same sizes always
// give the same atlas. nullopt, after logging which one, when a rectangle is larger than a page.
[[nodiscard]] std::optional<LightmapAtlas> packLightmaps(std::span<const LightmapSize> sizes, u32 pageSide);

// The atlas of a level: `asset` is what scene::buildLevel has made of it, with the vertices of its meshes,
// and the atlas has a region for each of its nodes. Those without a lightmap (scene::lightmapNodes) have
// none, and neither have those whose mesh has no layout, with a warning: kay-cook makes the layouts of what
// is in content/levels. A region is as large as the layout of the mesh, whatever the scale of the node: the
// layout is already as fine as the most demanding of its nodes asks (scene::addLightmapNeeds). nullopt as
// packLightmaps.
[[nodiscard]] std::optional<LightmapAtlas> buildLightmapAtlas(const scene::Level& level,
                                                              const assets::SceneAsset& asset);

} // namespace kay::bake
