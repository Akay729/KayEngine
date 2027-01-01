// SPDX-License-Identifier: MIT
// import::unwrapLightmap and checkLightmapLayout.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/LightmapUnwrap.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::assets::LightmapLayout;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneMesh;
using kay::import::checkLightmapLayout;
using kay::import::LightmapLayoutReport;
using kay::import::LightmapLayoutSource;
using kay::import::LightmapUnwrapOptions;
using kay::import::unwrapLightmap;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::tests::ExpectedErrors;

namespace
{

// Each source is a part of its own.
[[nodiscard]] SceneMesh meshOf(const std::vector<kay::assets::Mesh>& sources)
{
    SceneMesh mesh;
    mesh.name = "Test";
    for (const kay::assets::Mesh& source : sources)
    {
        MeshPart part;
        part.firstIndex = static_cast<u32>(mesh.indices.size());
        part.indexCount = static_cast<u32>(source.indices.size());
        part.material = static_cast<u32>(mesh.parts.size());
        mesh.parts.push_back(part);
        for (const u16 index : source.indices)
        {
            mesh.indices.push_back(static_cast<u32>(mesh.vertices.size()) + index);
        }
        mesh.vertices.insert(mesh.vertices.end(), source.vertices.begin(), source.vertices.end());
    }
    kay::assets::computeBounds(mesh);
    return mesh;
}

[[nodiscard]] Vec3 positionOf(const SceneMesh& mesh, usize corner)
{
    const std::array<f32, 3>& p = mesh.vertices[mesh.indices[corner]].position;
    return {p[0], p[1], p[2]};
}

// Where a corner is on the layout, in texels.
[[nodiscard]] Vec2 texelOf(const SceneMesh& mesh, usize corner)
{
    const LightmapLayout& layout = mesh.lightmap;
    const std::array<u16, 2>& uv = layout.uvs[mesh.indices[corner]];
    return Vec2(static_cast<f32>(uv[0]), static_cast<f32>(uv[1])) / 65535.0f *
           Vec2(static_cast<f32>(layout.width), static_cast<f32>(layout.height));
}

// The fraction of the surface in triangles with an edge that has more than `limit` times the texels of
// `density`, or less than that part of them.
[[nodiscard]] f32 stretchedSurface(const SceneMesh& mesh, f32 density, f32 limit)
{
    f32 surface = 0.0f;
    f32 stretched = 0.0f;
    for (usize first = 0; first < mesh.indices.size(); first += 3)
    {
        const Vec3 a = positionOf(mesh, first);
        const f32 area =
            0.5f * glm::length(glm::cross(positionOf(mesh, first + 1) - a, positionOf(mesh, first + 2) - a));
        bool isStretched = false;
        for (usize i = 0; i < 3; ++i)
        {
            const usize from = first + i;
            const usize to = first + (i + 1) % 3;
            const f32 wanted = density * glm::length(positionOf(mesh, to) - positionOf(mesh, from));
            const f32 texels = glm::length(texelOf(mesh, to) - texelOf(mesh, from));
            isStretched = isStretched || texels > wanted * limit || texels * limit < wanted;
        }
        surface += area;
        stretched += isStretched ? area : 0.0f;
    }
    return stretched / surface;
}

[[nodiscard]] bool sameCorners(const SceneMesh& a, const SceneMesh& b)
{
    return std::ranges::equal(a.indices, b.indices,
                              [&](u32 x, u32 y)
                              {
                                  const MeshVertex& v = a.vertices[x];
                                  const MeshVertex& w = b.vertices[y];
                                  return v.position == w.position && v.normal == w.normal && v.uv == w.uv &&
                                         v.tangent == w.tangent;
                              });
}

// A flat square in the xz plane, of side 1, with the second uvs that `uvOf` gives to its corners. `copies` of
// them are side by side.
template <typename UvOf>
[[nodiscard]] SceneMesh squares(u32 copies, const UvOf& uvOf)
{
    SceneMesh mesh;
    mesh.name = "Squares";
    for (u32 copy = 0; copy < copies; ++copy)
    {
        const u32 base = copy * 4;
        for (u32 i = 0; i < 4; ++i)
        {
            const Vec2 corner(static_cast<f32>(i % 2), static_cast<f32>(i / 2));
            MeshVertex vertex{};
            vertex.position = {corner.x + 2.0f * static_cast<f32>(copy), 0.0f, corner.y};
            vertex.normal = {0.0f, 1.0f, 0.0f};
            mesh.vertices.push_back(vertex);
            const Vec2 uv = uvOf(copy, corner);
            mesh.secondUvs.push_back({uv.x, uv.y});
        }
        for (const u32 index : {0u, 2u, 1u, 1u, 2u, 3u})
        {
            mesh.indices.push_back(base + index);
        }
    }
    MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size());
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
    return mesh;
}

} // namespace

TEST_CASE("import::unwrapLightmap: every texel has one piece of the surface, at the density asked")
{
    SceneMesh mesh;
    f32 density = 40.0f;
    bool isFlat = true; // its charts are not stretched at all
    SUBCASE("a cube")
    {
        mesh = meshOf({kay::assets::makeCube(1.0f)});
    }
    SUBCASE("a cube in centimeters")
    {
        mesh = meshOf({kay::assets::makeCube(100.0f)});
        density = 0.4f;
    }
    SUBCASE("a sphere")
    {
        mesh = meshOf({kay::assets::makeSphere(0.5f, 48, 24)});
        isFlat = false;
    }
    SUBCASE("two parts in the same place")
    {
        mesh = meshOf({kay::assets::makeCube(1.0f), kay::assets::makeCube(1.0f)});
    }
    const SceneMesh before = mesh;
    REQUIRE((unwrapLightmap(mesh, {density}) == LightmapLayoutSource::Computed));

    const LightmapLayout& layout = mesh.lightmap;
    CHECK(layout.uvs.size() == mesh.vertices.size());
    CHECK(layout.texelsPerUnit == density);
    const LightmapLayoutReport report = checkLightmapLayout(mesh);
    CAPTURE(layout.width);
    CAPTURE(layout.height);
    CHECK(report.charts >= 6);
    CHECK(report.covered > 0);
    CHECK(report.covered < layout.width * layout.height);
    CHECK(report.folded == 0);
    CHECK(report.shared == 0);

    if (isFlat)
    {
        CHECK(stretchedSurface(mesh, density, 1.01f) == 0.0f);
    }
    else
    {
        // A few small triangles are where the charts of a curved surface give way.
        CHECK(stretchedSurface(mesh, density, 2.0f) < 0.01f);
        CHECK(stretchedSurface(mesh, density, 1.25f) < 0.05f);
    }

    // The same triangles, in the same order, in the same parts.
    CHECK(mesh.vertices.size() >= before.vertices.size());
    CHECK(sameCorners(mesh, before));
    REQUIRE(mesh.parts.size() == before.parts.size());
    for (usize i = 0; i < mesh.parts.size(); ++i)
    {
        CHECK(mesh.parts[i].firstIndex == before.parts[i].firstIndex);
        CHECK(mesh.parts[i].indexCount == before.parts[i].indexCount);
        CHECK(mesh.parts[i].material == before.parts[i].material);
    }

    // And the same again.
    SceneMesh again = before;
    REQUIRE((unwrapLightmap(again, {density}) == LightmapLayoutSource::Computed));
    CHECK((again.lightmap.uvs == layout.uvs));
    CHECK((again.indices == mesh.indices));
}

TEST_CASE("import::unwrapLightmap: optimizing the mesh keeps the layout")
{
    SceneMesh mesh = meshOf({kay::assets::makeSphere(0.5f, 64, 32)});
    REQUIRE((unwrapLightmap(mesh, {40.0f}) == LightmapLayoutSource::Computed));
    const LightmapLayoutReport before = checkLightmapLayout(mesh);
    kay::import::optimizeMesh(mesh);
    REQUIRE(mesh.parts[0].lodCount > 0);
    CHECK(mesh.lightmap.uvs.size() == mesh.vertices.size());
    const LightmapLayoutReport after = checkLightmapLayout(mesh);
    CHECK(after.charts == before.charts);
    CHECK(after.covered == before.covered);
    CHECK(after.folded == 0);
    CHECK(after.shared == 0);
}

TEST_CASE("import::unwrapLightmap: the second uvs of the file, when they are good for it")
{
    // Two squares, each in its half of the texture, with room around.
    const auto apart = [](u32 copy, const Vec2& corner)
    {
        return Vec2(0.05f + 0.5f * static_cast<f32>(copy), 0.05f) + 0.4f * corner;
    };
    SceneMesh mesh = squares(2, apart);
    const SceneMesh before = mesh;
    REQUIRE((unwrapLightmap(mesh, {20.0f}) == LightmapLayoutSource::File));
    // The mesh itself does not change.
    CHECK((mesh.indices == before.indices));
    CHECK(mesh.vertices.size() == before.vertices.size());
    CHECK(mesh.lightmap.texelsPerUnit >= 20.0f);
    CHECK(mesh.lightmap.texelsPerUnit < 21.0f);
    CHECK(stretchedSurface(mesh, mesh.lightmap.texelsPerUnit, 1.01f) == 0.0f);
    CHECK(checkLightmapLayout(mesh).charts == 2);
    CHECK(checkLightmapLayout(mesh).shared == 0);

    // With these it does its own.
    const ExpectedErrors expectedErrors;
    SUBCASE("one over the other")
    {
        mesh = squares(2, [](u32, const Vec2& corner) { return 0.1f + 0.8f * corner; });
    }
    SUBCASE("too near")
    {
        mesh = squares(2, [](u32 copy, const Vec2& corner)
                       { return Vec2(0.5f * static_cast<f32>(copy), 0.0f) + 0.499f * corner; });
    }
    SUBCASE("outside the texture")
    {
        mesh = squares(1, [](u32, const Vec2& corner) { return 2.0f * corner; });
    }
    SUBCASE("without a place for one of them")
    {
        mesh = squares(2, [](u32 copy, const Vec2& corner)
                       { return copy == 0 ? 0.1f + 0.8f * corner : Vec2(0.5f, 0.5f); });
    }
    SUBCASE("that are not numbers")
    {
        mesh = squares(1, [](u32, const Vec2& corner)
                       { return corner + std::numeric_limits<f32>::quiet_NaN(); });
    }
    CHECK((unwrapLightmap(mesh, {20.0f}) == LightmapLayoutSource::Computed));
    const LightmapLayoutReport report = checkLightmapLayout(mesh);
    CHECK(report.folded == 0);
    CHECK(report.shared == 0);
}

TEST_CASE("import::unwrapLightmap: what does not fit gets fewer texels, and nothing gets no layout")
{
    const ExpectedErrors expectedErrors;
    SceneMesh mesh = meshOf({kay::assets::makeCube(1.0f)});
    LightmapUnwrapOptions options;
    options.texelsPerUnit = 200.0f;
    options.maxSide = 128;
    REQUIRE((unwrapLightmap(mesh, options) == LightmapLayoutSource::Computed));
    CHECK(mesh.lightmap.width <= 128);
    CHECK(mesh.lightmap.height <= 128);
    CHECK(mesh.lightmap.texelsPerUnit < 60.0f);
    CHECK(mesh.lightmap.texelsPerUnit > 20.0f);
    CHECK(checkLightmapLayout(mesh).shared == 0);

    SceneMesh empty;
    CHECK((unwrapLightmap(empty, {20.0f}) == LightmapLayoutSource::None));
    CHECK(empty.lightmap.isEmpty());
    CHECK(checkLightmapLayout(empty).covered == 0);

    // A triangle without an area.
    SceneMesh line = squares(1, [](u32, const Vec2& corner) { return corner; });
    line.secondUvs.clear();
    for (MeshVertex& vertex : line.vertices)
    {
        vertex.position[0] = 0.0f;
    }
    CHECK((unwrapLightmap(line, {20.0f}) == LightmapLayoutSource::None));
    CHECK(line.lightmap.isEmpty());
}

TEST_CASE("import::unwrapLightmap: a triangle without an area lies over nothing")
{
    // A cube, and a triangle as thin as a line between two of its corners and the middle of them: each is in
    // charts of its own.
    SceneMesh mesh = meshOf({kay::assets::makeCube(1.0f)});
    const auto base = static_cast<u32>(mesh.vertices.size());
    for (const f32 at : {-0.5f, 0.0f, 0.5f})
    {
        MeshVertex vertex{};
        vertex.position = {at, at, at};
        vertex.normal = {0.0f, 1.0f, 0.0f};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2});
    mesh.parts[0].indexCount += 3;
    const SceneMesh before = mesh;
    REQUIRE((unwrapLightmap(mesh, {40.0f}) == LightmapLayoutSource::Computed));
    CHECK(sameCorners(mesh, before));
    const LightmapLayoutReport report = checkLightmapLayout(mesh);
    CHECK(report.charts == 6);
    CHECK(report.folded == 0);
    CHECK(report.shared == 0);
    const usize last = mesh.indices.size() - 3;
    CHECK(texelOf(mesh, last) == texelOf(mesh, last + 1));
    CHECK(texelOf(mesh, last) == texelOf(mesh, last + 2));
}

TEST_CASE("import::checkLightmapLayout: what is over something else, and what is too near")
{
    const auto withLayout = [](u32 gap)
    {
        // Two squares of 8 x 8 texels, with `gap` texels between them: a quarter of a texel to the right, so
        // that no center is on the line between two triangles.
        SceneMesh mesh = squares(2, [](u32, const Vec2& corner) { return corner; });
        mesh.secondUvs.clear();
        mesh.lightmap.width = 32;
        mesh.lightmap.height = 16;
        mesh.lightmap.texelsPerUnit = 8.0f;
        const auto packed = [](f32 texel, f32 size)
        {
            return static_cast<u16>(std::lround(texel / size * 65535.0f));
        };
        for (u32 i = 0; i < 8; ++i)
        {
            const u32 x = 2 + (i / 4) * (8 + gap) + (i % 2) * 8;
            const u32 y = 2 + (i % 4 / 2) * 8;
            mesh.lightmap.uvs.push_back(
                {packed(static_cast<f32>(x) + 0.25f, 32.0f), packed(static_cast<f32>(y), 16.0f)});
        }
        return mesh;
    };
    const LightmapLayoutReport apart = checkLightmapLayout(withLayout(2));
    CHECK(apart.charts == 2);
    CHECK(apart.covered == 128);
    CHECK(apart.folded == 0);
    CHECK(apart.shared == 0);
    // One texel between them is read for both, along the whole side.
    const LightmapLayoutReport near = checkLightmapLayout(withLayout(1));
    CHECK(near.folded == 0);
    CHECK(near.shared >= 8);

    SceneMesh folded = withLayout(2);
    std::copy_n(folded.lightmap.uvs.begin(), 4, folded.lightmap.uvs.begin() + 4);
    const LightmapLayoutReport over = checkLightmapLayout(folded);
    CHECK(over.covered == 64);
    CHECK(over.folded == 64);
    CHECK(over.shared >= 64);
}
