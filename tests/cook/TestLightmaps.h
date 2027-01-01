// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/LightmapFile.h"
#include "kay/io/FileSystem.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"
#include "render/TestBlocks.h"

namespace kay::tests
{

// Lightmaps as kay-bake would write them, for every object that gets one of a level whose meshes are cooked
// in content:/.cooked: all in the corner of one black page.
[[nodiscard]] inline import::BakedLightmaps testLightmaps(const io::FileSystem& files,
                                                          const scene::Level& level)
{
    import::BakedLightmaps lightmaps;
    const std::vector<bool> lit = scene::lightmapNodes(level);
    u32 side = 4;
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        if (!lit[i])
        {
            continue;
        }
        const std::string path =
            "content:/.cooked/" + assets::cookedFileName(level.nodes[i].mesh, assets::CookedKind::Mesh);
        const auto bytes = files.readFile(path);
        REQUIRE(bytes.has_value());
        const auto mesh = assets::readCookedMesh(*bytes, path);
        REQUIRE(mesh.has_value());
        const u32 width = mesh->lightmap.width;
        const u32 height = mesh->lightmap.height;
        lightmaps.places.push_back(
            {{level.nodes[i].id, 0, 0, 0, width, height}, import::lightmapLayoutHash(*mesh)});
        side = std::max({side, (width + 3) / 4 * 4, (height + 3) / 4 * 4});
    }
    std::ranges::sort(lightmaps.places, {}, [](const import::BakedPlace& baked) { return baked.place.node; });
    const auto blackPage = [side](assets::PixelFormat format)
    {
        assets::Image image;
        image.width = side;
        image.height = side;
        image.format = format;
        image.colorSpace = assets::ColorSpace::Linear;
        image.levels = assets::imageLevels(format, side, side, 1);
        image.pixels.resize(image.levels[0].size);
        const auto file = import::writeKtx2(image, hash128(image.pixels));
        REQUIRE(file.has_value());
        return *file;
    };
    lightmaps.pages.push_back(
        {side, side, blackPage(assets::PixelFormat::Bc6h), blackPage(assets::PixelFormat::Bc7)});
    return lightmaps;
}

// A probe drawn from `position`, in a room of 4 x 3 x 6 meters around it, that sees the same everywhere.
[[nodiscard]] inline import::BakedReflection testReflection(const math::Vec3& position)
{
    import::BakedReflection reflection;
    reflection.probe.position = position;
    reflection.probe.center = position;
    reflection.probe.halfSize = {2.0f, 1.5f, 3.0f};
    reflection.probe.fade = 0.5f;
    reflection.probe.luminance = 1.0f;
    reflection.probe.side = 128;
    const auto image = evenReflection(math::Vec3(1.0f));
    const auto file = import::writeKtx2(*image, hash128(image->pixels));
    REQUIRE(file.has_value());
    reflection.image = *file;
    return reflection;
}

} // namespace kay::tests
