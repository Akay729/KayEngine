// SPDX-License-Identifier: MIT
#pragma once

// The lightmaps of a level: textures with the light that kay-bake has computed ahead, and where each object
// has its own in them.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::assets
{

// Two images of the same size, in files of their own (loadCookedImage), with one level each.
struct LightmapPage
{
    u32 width = 0; // in texels: multiples of 4, at most kMaxLightmapSide
    u32 height = 0;
    // PixelFormat::Bc6h: the light that reaches the surface from everywhere, but straight from a lamp only if
    // the lamp is BakeMode::Baked; a linear color in lux.
    Guid light;
    // PixelFormat::Bc7: where that light comes from, a vector of the world whose axes go from -1, written 0,
    // to 1. The more the directions are different, the shorter it is.
    Guid direction;

    [[nodiscard]] bool operator==(const LightmapPage& other) const = default;
};

// The rectangle of a page over which the LightmapLayout of an object lies, in texels from the top left
// corner.
struct LightmapPlace
{
    u32 node = 0; // scene::LevelNode::id
    u32 page = 0; // into Lightmaps::pages
    u32 x = 0;
    u32 y = 0;
    u32 width = 0;
    u32 height = 0;

    [[nodiscard]] bool operator==(const LightmapPlace& other) const = default;
};

struct Lightmaps
{
    std::vector<LightmapPage> pages;
    std::vector<LightmapPlace> places; // from the lowest node, each with one place

    [[nodiscard]] bool isEmpty() const { return places.empty(); }
    // nullptr for an object without a lightmap.
    [[nodiscard]] const LightmapPlace* find(u32 node) const;

    [[nodiscard]] bool operator==(const Lightmaps& other) const = default;
};

// What makes no sense in the sizes of the pages and in the places; empty when everything does. The Guids do
// not count. For whoever has them from a file.
[[nodiscard]] std::string findProblem(const Lightmaps& lightmaps);

// What kay-cook has made of the lightmaps of a level (CookedKind::Lightmaps). nullopt, after logging why with
// `name`, for a file that is damaged, or is something else.
[[nodiscard]] std::optional<Lightmaps> readCookedLightmaps(std::span<const std::byte> file,
                                                           std::string_view name);
// Those of the level whose Guid is `level`, in `folder`, such as "content:/.cooked": empty when it has none.
[[nodiscard]] std::optional<Lightmaps> openCookedLightmaps(const io::FileSystem& files,
                                                           std::string_view folder, const Guid& level);

} // namespace kay::assets
