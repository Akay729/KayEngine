// SPDX-License-Identifier: MIT
// bake::packLightmaps and bake::buildLightmapAtlas: where the lightmap of each instance goes.
#include <algorithm>
#include <array>
#include <optional>
#include <random>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

using kay::f32;
using kay::f64;
using kay::Guid;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::SceneAsset;
using kay::bake::buildLightmapAtlas;
using kay::bake::kLightmapBlockSide;
using kay::bake::LightmapAtlas;
using kay::bake::LightmapRegion;
using kay::bake::LightmapSize;
using kay::bake::packLightmaps;
using kay::scene::Level;
using kay::scene::LevelNode;

namespace
{

// Each region as large as it was asked for, inside its page, on the corner of a block, and with no block that
// another one has too; no page larger than it has to be.
void checkAtlas(const LightmapAtlas& atlas, const std::vector<LightmapSize>& sizes, u32 pageSide)
{
    REQUIRE(atlas.regions.size() == sizes.size());
    std::vector<std::vector<bool>> taken;
    std::vector<LightmapSize> used(atlas.pages.size());
    for (const LightmapSize& page : atlas.pages)
    {
        CHECK(page.width <= pageSide);
        CHECK(page.height <= pageSide);
        CHECK(page.width % kLightmapBlockSide == 0u);
        CHECK(page.height % kLightmapBlockSide == 0u);
        taken.emplace_back(usize{page.width / kLightmapBlockSide} * (page.height / kLightmapBlockSide));
    }
    u32 wrong = 0; // not a CHECK for each: there are thousands of them
    u32 shared = 0;
    for (usize i = 0; i < sizes.size(); ++i)
    {
        const LightmapRegion& region = atlas.regions[i];
        CAPTURE(i);
        REQUIRE(region.isValid());
        REQUIRE(region.page < atlas.pages.size());
        const LightmapSize& page = atlas.pages[region.page];
        REQUIRE(region.x + region.width <= page.width);
        REQUIRE(region.y + region.height <= page.height);
        wrong += region.width != sizes[i].width || region.height != sizes[i].height ? 1u : 0u;
        wrong += region.x % kLightmapBlockSide != 0 || region.y % kLightmapBlockSide != 0 ? 1u : 0u;
        for (u32 y = region.y / kLightmapBlockSide; y * kLightmapBlockSide < region.y + region.height; ++y)
        {
            for (u32 x = region.x / kLightmapBlockSide; x * kLightmapBlockSide < region.x + region.width; ++x)
            {
                std::vector<bool>::reference block =
                    taken[region.page][usize{y} * (page.width / kLightmapBlockSide) + x];
                shared += block ? 1u : 0u;
                block = true;
            }
        }
        LightmapSize& corner = used[region.page];
        corner.width = std::max(corner.width, region.x + region.width);
        corner.height = std::max(corner.height, region.y + region.height);
    }
    CHECK(wrong == 0u);
    CHECK(shared == 0u);
    for (usize page = 0; page < atlas.pages.size(); ++page)
    {
        CHECK(atlas.pages[page].width - used[page].width < kLightmapBlockSide);
        CHECK(atlas.pages[page].height - used[page].height < kLightmapBlockSide);
    }
}

[[nodiscard]] std::vector<LightmapSize> randomSizes(u32 count, u32 largest, u32 seed)
{
    std::mt19937 random(seed);
    std::vector<LightmapSize> sizes(count);
    for (LightmapSize& size : sizes)
    {
        size.width = 3 + static_cast<u32>(random() % (largest - 2));
        size.height = 3 + static_cast<u32>(random() % (largest - 2));
    }
    return sizes;
}

[[nodiscard]] u64 areaOf(const std::vector<LightmapSize>& sizes)
{
    u64 area = 0;
    for (const LightmapSize& size : sizes)
    {
        area += u64{size.width} * size.height;
    }
    return area;
}

// A node with a mesh: which one, assetOf says.
[[nodiscard]] LevelNode meshNode(u32 id, u32 parent = 0)
{
    LevelNode node;
    node.id = id;
    node.parent = parent;
    node.name = "node";
    node.mesh = Guid{1, 1};
    return node;
}

[[nodiscard]] SceneAsset assetOf(const std::vector<u32>& meshOfNode)
{
    SceneAsset asset;
    asset.meshes.resize(3);
    asset.meshes[0].lightmap.width = 30;
    asset.meshes[0].lightmap.height = 20;
    asset.meshes[1].lightmap.width = 7;
    asset.meshes[1].lightmap.height = 9;
    for (kay::assets::SceneMesh& mesh : asset.meshes)
    {
        mesh.vertices.resize(3);
    }
    // The third mesh has no layout.
    asset.meshes[0].lightmap.uvs.resize(3);
    asset.meshes[1].lightmap.uvs.resize(3);
    for (const u32 mesh : meshOfNode)
    {
        kay::assets::Node& node = asset.nodes.emplace_back();
        node.mesh = mesh;
    }
    return asset;
}

} // namespace

TEST_CASE("bake::packLightmaps: the rectangles do not overlap and the pages are cut to them")
{
    SUBCASE("one")
    {
        const std::vector<LightmapSize> sizes = {{13, 6}};
        const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, 1024);
        REQUIRE(atlas.has_value());
        REQUIRE(atlas->pages.size() == 1u);
        CHECK((atlas->pages[0] == LightmapSize{16, 8}));
        CHECK((atlas->regions[0] == LightmapRegion{0, 0, 0, 13, 6}));
    }
    SUBCASE("many small ones")
    {
        const std::vector<LightmapSize> sizes = randomSizes(2000, 40, 1);
        const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, 2048);
        REQUIRE(atlas.has_value());
        CHECK(atlas->pages.size() == 1u);
        checkAtlas(*atlas, sizes, 2048);
    }
    SUBCASE("more than a page holds")
    {
        const std::vector<LightmapSize> sizes = randomSizes(900, 200, 2);
        const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, 1024);
        REQUIRE(atlas.has_value());
        CHECK(atlas->pages.size() > 1u);
        checkAtlas(*atlas, sizes, 1024);
        // All the pages but the last one are nearly full.
        const f64 full = static_cast<f64>(areaOf(sizes)) / (1024.0 * 1024.0);
        CHECK(static_cast<f64>(atlas->pages.size()) <= full * 1.1 + 1.0);
    }
    SUBCASE("as large as the page")
    {
        const std::vector<LightmapSize> sizes = {{4, 4}, {1024, 1024}, {1024, 1021}, {1, 1}};
        const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, 1024);
        REQUIRE(atlas.has_value());
        CHECK(atlas->pages.size() == 3u);
        checkAtlas(*atlas, sizes, 1024);
    }
}

TEST_CASE("bake::packLightmaps: a rectangle fills the room that the larger ones have left")
{
    // The tall one leaves 24 columns free in the first page, and the smallest goes there although a second
    // page is open.
    const std::vector<LightmapSize> sizes = {{24, 30}, {1000, 1024}, {1000, 1000}};
    const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, 1024);
    REQUIRE(atlas.has_value());
    CHECK(atlas->pages.size() == 2u);
    CHECK((atlas->regions[0] == LightmapRegion{0, 1000, 0, 24, 30}));
    checkAtlas(*atlas, sizes, 1024);
}

TEST_CASE("bake::packLightmaps: the same rectangles always go to the same places")
{
    // Many have the same size, so that only their order tells them apart.
    const std::vector<LightmapSize> sizes = randomSizes(3000, 12, 3);
    const std::optional<LightmapAtlas> first = packLightmaps(sizes, 1024);
    const std::optional<LightmapAtlas> second = packLightmaps(sizes, 1024);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK((*first == *second));
}

TEST_CASE("bake::packLightmaps: what has no area gets no place and what is too large is an error")
{
    const std::vector<LightmapSize> none = {{0, 0}, {10, 0}, {8, 8}};
    const std::optional<LightmapAtlas> atlas = packLightmaps(none, 1024);
    REQUIRE(atlas.has_value());
    CHECK_FALSE(atlas->regions[0].isValid());
    CHECK_FALSE(atlas->regions[1].isValid());
    CHECK(atlas->regions[2].isValid());
    CHECK(atlas->pages.size() == 1u);

    const std::optional<LightmapAtlas> empty = packLightmaps({}, 1024);
    REQUIRE(empty.has_value());
    CHECK(empty->pages.empty());

    const kay::tests::ExpectedErrors expected;
    CHECK_FALSE(packLightmaps(std::array{LightmapSize{8, 8}, LightmapSize{1025, 8}}, 1024).has_value());
    CHECK_FALSE(packLightmaps(std::array{LightmapSize{8, 1025}}, 1024).has_value());
}

TEST_CASE("bake::buildLightmapAtlas: each node that never moves has a region as large as its layout")
{
    Level level;
    level.lightmaps.pageSide = 1024;
    level.nodes = {meshNode(1), meshNode(2), meshNode(3), meshNode(4, 3),
                   meshNode(5), LevelNode{}, meshNode(7)};
    level.nodes[2].mass = 3.0f;            // it moves, and 4 goes with it
    level.nodes[4].lightmapDensity = 0.0f; // left out by who made the level
    level.nodes[5].id = 6;                 // no mesh
    const SceneAsset asset = assetOf({0, 1, 0, 0, 0, kay::assets::kNoIndex, 0});

    const std::optional<LightmapAtlas> atlas = buildLightmapAtlas(level, asset);
    REQUIRE(atlas.has_value());
    REQUIRE(atlas->regions.size() == 7u);
    for (const usize without : {usize{2}, usize{3}, usize{4}, usize{5}})
    {
        CAPTURE(without);
        CHECK_FALSE(atlas->regions[without].isValid());
    }
    const LightmapAtlas lit{atlas->pages, {atlas->regions[0], atlas->regions[1], atlas->regions[6]}};
    checkAtlas(lit, {{30, 20}, {7, 9}, {30, 20}}, 1024);
}

TEST_CASE("bake::buildLightmapAtlas: a mesh without a layout has no region and the others keep theirs")
{
    Level level;
    level.nodes = {meshNode(1), meshNode(2), meshNode(3)};
    const SceneAsset asset = assetOf({2, 0, 2});
    const kay::tests::ExpectedErrors expected; // the warning
    const std::optional<LightmapAtlas> atlas = buildLightmapAtlas(level, asset);
    REQUIRE(atlas.has_value());
    CHECK_FALSE(atlas->regions[0].isValid());
    CHECK(atlas->regions[1].isValid());
    CHECK_FALSE(atlas->regions[2].isValid());
}
