// SPDX-License-Identifier: MIT
// The seams of the lightmaps: which edges are one, and the light on their two sides once they are closed.
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapImage.h"
#include "kay/bake/LightmapSeams.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::bake::LightmapAtlas;
using kay::bake::LightmapImage;
using kay::bake::LightmapRegion;
using kay::bake::LightmapSeam;
using kay::bake::TexelState;
using kay::math::Vec2;
using kay::math::Vec3;

namespace
{

constexpr u32 kWidth = 40; // of the layout, in texels
constexpr u32 kHeight = 20;

struct Corner
{
    Vec3 position;
    Vec2 texel; // of the layout
};

// Four vertices of its own for each quad, in order around it.
void addQuad(SceneMesh& mesh, const std::array<Corner, 4>& corners, const Vec3& normal)
{
    const auto first = static_cast<u32>(mesh.vertices.size());
    for (const Corner& corner : corners)
    {
        MeshVertex& vertex = mesh.vertices.emplace_back();
        vertex.position = {corner.position.x, corner.position.y, corner.position.z};
        vertex.normal = {normal.x, normal.y, normal.z};
        mesh.lightmap.uvs.push_back({static_cast<u16>(std::lround(corner.texel.x / kWidth * 65535.0f)),
                                     static_cast<u16>(std::lround(corner.texel.y / kHeight * 65535.0f))});
    }
    for (const u32 index : {0u, 1u, 2u, 0u, 2u, 3u})
    {
        mesh.indices.push_back(first + index);
    }
}

// A floor of two squares side by side, each a chart of 14 x 14 texels. The second one is turned: the edge
// that they share is the right side of the first, and the lower side of the second. With `isBent` the second
// square is a wall.
[[nodiscard]] SceneAsset makeFloor(bool isBent)
{
    SceneAsset asset;
    SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.lightmap.width = kWidth;
    mesh.lightmap.height = kHeight;
    addQuad(mesh,
            {{{{-1.0f, 0.0f, 0.0f}, {2.0f, 2.0f}},
              {{-1.0f, 0.0f, 1.0f}, {2.0f, 16.0f}},
              {{0.0f, 0.0f, 1.0f}, {16.0f, 16.0f}},
              {{0.0f, 0.0f, 0.0f}, {16.0f, 2.0f}}}},
            {0.0f, 1.0f, 0.0f});
    const Vec3 away = isBent ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
    addQuad(mesh,
            {{{{0.0f, 0.0f, 0.0f}, {20.0f, 16.0f}},
              {{0.0f, 0.0f, 1.0f}, {34.0f, 16.0f}},
              {Vec3(0.0f, 0.0f, 1.0f) + away, {34.0f, 2.0f}},
              {away, {20.0f, 2.0f}}}},
            isBent ? Vec3(-1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f));
    MeshPart& part = mesh.parts.emplace_back();
    part.indexCount = static_cast<u32>(mesh.indices.size());
    asset.nodes.emplace_back().mesh = 0;
    return asset;
}

[[nodiscard]] LightmapAtlas makeAtlas()
{
    LightmapAtlas atlas;
    atlas.pages.push_back({64, 32});
    LightmapRegion& region = atlas.regions.emplace_back();
    region.page = 0;
    region.x = 8;
    region.y = 4;
    region.width = kWidth;
    region.height = kHeight;
    return atlas;
}

// The two charts of makeFloor on the page of makeAtlas, each with its own light, which changes along z.
[[nodiscard]] LightmapImage makeImage(f32 first, f32 second)
{
    LightmapImage image;
    image.width = 64;
    image.height = 32;
    const usize count = usize{image.width} * image.height;
    image.light.assign(count, Vec3(0.0f));
    image.direction.assign(count, Vec3(0.0f));
    image.states.assign(count, TexelState::Free);
    for (u32 row = 0; row < 14; ++row)
    {
        for (u32 column = 0; column < 14; ++column)
        {
            const usize a = usize{4 + 2 + row} * image.width + 8 + 2 + column;
            image.states[a] = TexelState::Lit;
            image.light[a] = Vec3(first + 0.1f * static_cast<f32>(row));
            image.direction[a] = Vec3(0.0f, 0.9f, 0.0f);
            const usize b = usize{4 + 2 + row} * image.width + 8 + 20 + column;
            image.states[b] = TexelState::Lit;
            image.light[b] = Vec3(second + 0.1f * static_cast<f32>(column));
            image.direction[b] = Vec3(0.0f, 0.7f, 0.3f);
        }
    }
    kay::bake::fillLightmap(image);
    return image;
}

} // namespace

TEST_CASE("bake::LightmapSeams: an edge that the layout cuts is in two places of the page")
{
    const std::vector<std::vector<LightmapSeam>> pages =
        kay::bake::findLightmapSeams(makeAtlas(), makeFloor(false));
    REQUIRE(pages.size() == 1u);
    REQUIRE(pages[0].size() == 1u);
    // With the corner of the region. The ends are in the same order on both sides, whichever it is.
    const LightmapSeam& seam = pages[0][0];
    const bool isForward = seam.sides[0].from.y < seam.sides[0].to.y;
    const Vec2 a0 = isForward ? seam.sides[0].from : seam.sides[0].to;
    const Vec2 a1 = isForward ? seam.sides[0].to : seam.sides[0].from;
    const Vec2 b0 = isForward ? seam.sides[1].from : seam.sides[1].to;
    const Vec2 b1 = isForward ? seam.sides[1].to : seam.sides[1].from;
    CHECK(glm::distance(a0, Vec2(24.0f, 6.0f)) < 0.01f);
    CHECK(glm::distance(a1, Vec2(24.0f, 20.0f)) < 0.01f);
    CHECK(glm::distance(b0, Vec2(28.0f, 20.0f)) < 0.01f);
    CHECK(glm::distance(b1, Vec2(42.0f, 20.0f)) < 0.01f);
}

TEST_CASE("bake::LightmapSeams: an edge where the surface bends, or that is whole, is no seam")
{
    CHECK(kay::bake::findLightmapSeams(makeAtlas(), makeFloor(true))[0].empty());

    // The same two squares with the second chart against the first: the two sides are in the same place.
    SceneAsset whole = makeFloor(false);
    std::vector<std::array<u16, 2>>& uvs = whole.meshes[0].lightmap.uvs;
    uvs[4] = uvs[3];
    uvs[5] = uvs[2];
    CHECK(kay::bake::findLightmapSeams(makeAtlas(), whole)[0].empty());

    // A node without a place on the page has none either.
    LightmapAtlas nowhere = makeAtlas();
    nowhere.regions[0] = {};
    CHECK(kay::bake::findLightmapSeams(nowhere, makeFloor(false))[0].empty());
}

TEST_CASE("bake::LightmapSeams: a closed seam has the same light on its two sides")
{
    const std::vector<LightmapSeam> seams =
        kay::bake::findLightmapSeams(makeAtlas(), makeFloor(false)).front();
    const LightmapImage before = makeImage(10.0f, 12.0f);
    LightmapImage after = before;
    kay::bake::closeLightmapSeams(after, seams);

    const kay::bake::SeamDifference open = kay::bake::measureLightmapSeams(before, seams);
    const kay::bake::SeamDifference closed = kay::bake::measureLightmapSeams(after, seams);
    MESSAGE("from " << open.average << " lx to " << closed.average);
    CHECK(open.average == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(closed.average < 0.02f * open.average);
    CHECK(closed.relative < 0.005f);

    // The two meet halfway, and only the texels that the filter reads along the edge change.
    f32 sum = 0.0f;
    for (usize i = 0; i < after.light.size(); ++i)
    {
        const auto x = static_cast<u32>(i % after.width);
        const auto y = static_cast<u32>(i / after.width);
        const bool isAlongFirst = (x == 23 || x == 24) && y >= 5 && y <= 20;
        const bool isAlongSecond = (y == 19 || y == 20) && x >= 27 && x <= 42;
        if (!isAlongFirst && !isAlongSecond)
        {
            CAPTURE(x);
            CAPTURE(y);
            REQUIRE((after.light[i] == before.light[i]));
            REQUIRE((after.direction[i] == before.direction[i]));
        }
        sum += after.light[i].x - before.light[i].x;
    }
    CHECK(std::abs(sum) < 0.5f);
    const Vec3 middle = after.light[usize{13} * after.width + 23];
    CHECK(middle.x > 10.5f);
    CHECK(middle.x < 12.2f);
}

TEST_CASE("bake::LightmapSeams: the light stays positive and the directions no longer than one")
{
    const std::vector<LightmapSeam> seams =
        kay::bake::findLightmapSeams(makeAtlas(), makeFloor(false)).front();
    LightmapImage image = makeImage(0.0f, 500.0f);
    for (Vec3& direction : image.direction)
    {
        direction *= 1.1f;
    }
    kay::bake::closeLightmapSeams(image, seams);
    for (usize i = 0; i < image.light.size(); ++i)
    {
        REQUIRE(image.light[i].x >= 0.0f);
        REQUIRE(glm::length(image.direction[i]) <= 1.00001f);
    }
    // A page without seams is not touched.
    const LightmapImage before = image;
    kay::bake::closeLightmapSeams(image, {});
    CHECK((image.light == before.light));
    CHECK(kay::bake::measureLightmapSeams(image, {}).average == 0.0f);
}
