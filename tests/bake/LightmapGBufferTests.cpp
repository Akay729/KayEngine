// SPDX-License-Identifier: MIT
// bake::buildLightmapGBuffer: the points of the surfaces that the texels of the lightmaps stand for.
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <tuple>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/LightmapUnwrap.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::f64;
using kay::JobSystem;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::bake::buildLightmapGBuffer;
using kay::bake::LightmapAtlas;
using kay::bake::LightmapGBuffer;
using kay::bake::LightmapSize;
using kay::bake::LightmapTexel;
using kay::bake::PackedNormal;
using kay::bake::packLightmaps;
using kay::bake::packNormal;
using kay::bake::unpackNormal;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;

namespace
{

// A mesh whose layout has `width` x `height` texels: no triangles yet. With sides of 15 or 51 texels, which
// divide 65535, the uvs can be exactly on the lines between the texels: with others, a side that should be
// there grazes the next texels.
[[nodiscard]] SceneMesh emptyMesh(u32 width, u32 height)
{
    SceneMesh mesh;
    mesh.parts.emplace_back();
    mesh.lightmap.width = width;
    mesh.lightmap.height = height;
    mesh.lightmap.texelsPerUnit = 1.0f;
    return mesh;
}

// The nearest place to `texels`, in texels, that the uvs of a layout can say.
[[nodiscard]] std::array<u16, 2> layoutUv(const SceneMesh& mesh, const Vec2& texels)
{
    return {static_cast<u16>(std::round(texels.x / static_cast<f32>(mesh.lightmap.width) * 65535.0f)),
            static_cast<u16>(std::round(texels.y / static_cast<f32>(mesh.lightmap.height) * 65535.0f))};
}

[[nodiscard]] Vec2 texelsOf(const SceneMesh& mesh, const std::array<u16, 2>& uv)
{
    return {static_cast<f32>(uv[0]) / 65535.0f * static_cast<f32>(mesh.lightmap.width),
            static_cast<f32>(uv[1]) / 65535.0f * static_cast<f32>(mesh.lightmap.height)};
}

u32 addVertex(SceneMesh& mesh, const Vec3& position, const Vec3& normal, const std::array<u16, 2>& uv)
{
    MeshVertex vertex;
    vertex.position = {position.x, position.y, position.z};
    vertex.normal = {normal.x, normal.y, normal.z};
    mesh.vertices.push_back(vertex);
    mesh.lightmap.uvs.push_back(uv);
    return static_cast<u32>(mesh.vertices.size() - 1);
}

void addTriangle(SceneMesh& mesh, u32 a, u32 b, u32 c)
{
    mesh.indices.insert(mesh.indices.end(), {a, b, c});
    mesh.parts[0].indexCount += 3;
}

// A rectangle of the plane z = 0 seen from +Z, on the layout from `first` to `last`, in texels. A point of it
// is where its texel is: 1 meter is 1 texel, and the y of the layout goes up with that of space, so that the
// triangles turn clockwise on the layout.
[[nodiscard]] SceneMesh flatQuad(u32 width, u32 height, const Vec2& first, const Vec2& last)
{
    SceneMesh mesh = emptyMesh(width, height);
    for (const Vec2& corner : {first, Vec2(last.x, first.y), last, Vec2(first.x, last.y)})
    {
        const std::array<u16, 2> uv = layoutUv(mesh, corner);
        addVertex(mesh, Vec3(texelsOf(mesh, uv), 0.0f), Vec3(0.0f, 0.0f, 1.0f), uv);
    }
    addTriangle(mesh, 0, 1, 2);
    addTriangle(mesh, 0, 2, 3);
    return mesh;
}

u32 addNode(SceneAsset& asset, u32 mesh, const Mat4& world = Mat4(1.0f))
{
    kay::assets::Node& node = asset.nodes.emplace_back();
    node.name = "node";
    node.mesh = mesh;
    for (u32 i = 0; i < 16; ++i)
    {
        node.worldTransform[i] =
            world[static_cast<Mat4::length_type>(i / 4)][static_cast<Mat4::length_type>(i % 4)];
    }
    return static_cast<u32>(asset.nodes.size() - 1);
}

[[nodiscard]] LightmapAtlas atlasOf(const SceneAsset& asset, u32 pageSide = 1024)
{
    std::vector<LightmapSize> sizes;
    for (const kay::assets::Node& node : asset.nodes)
    {
        sizes.push_back(node.mesh == kay::assets::kNoIndex
                            ? LightmapSize{}
                            : LightmapSize{asset.meshes[node.mesh].lightmap.width,
                                           asset.meshes[node.mesh].lightmap.height});
    }
    const std::optional<LightmapAtlas> atlas = packLightmaps(sizes, pageSide);
    REQUIRE(atlas.has_value());
    return *atlas;
}

[[nodiscard]] LightmapGBuffer gbufferOf(const SceneMesh& mesh, const Mat4& world = Mat4(1.0f))
{
    SceneAsset asset;
    asset.meshes.push_back(mesh);
    addNode(asset, 0, world);
    return buildLightmapGBuffer(atlasOf(asset), asset, nullptr);
}

[[nodiscard]] f64 coverageOf(const LightmapGBuffer& gbuffer)
{
    f64 sum = 0.0;
    for (const LightmapTexel& texel : gbuffer.texels)
    {
        sum += static_cast<f64>(texel.coveredFraction());
    }
    return sum;
}

[[nodiscard]] const LightmapTexel* findTexel(const LightmapGBuffer& gbuffer, u32 x, u32 y)
{
    const auto found = std::ranges::find_if(gbuffer.texels, [x, y](const LightmapTexel& texel)
                                            { return texel.x == x && texel.y == y; });
    return found != gbuffer.texels.end() ? &*found : nullptr;
}

// In order, each texel once, and the pages cover them all.
void checkOrder(const LightmapGBuffer& gbuffer)
{
    u32 unordered = 0;
    for (usize i = 1; i < gbuffer.texels.size(); ++i)
    {
        const LightmapTexel& a = gbuffer.texels[i - 1];
        const LightmapTexel& b = gbuffer.texels[i];
        unordered += std::tie(a.page, a.y, a.x) < std::tie(b.page, b.y, b.x) ? 0u : 1u;
    }
    CHECK(unordered == 0u);
    u32 next = 0;
    u32 elsewhere = 0;
    for (usize page = 0; page < gbuffer.pages.size(); ++page)
    {
        CHECK(gbuffer.pages[page].first == next);
        next += gbuffer.pages[page].count;
        REQUIRE(next <= gbuffer.texels.size());
        for (u32 i = gbuffer.pages[page].first; i < next; ++i)
        {
            elsewhere += gbuffer.texels[i].page == page ? 0u : 1u;
        }
    }
    CHECK(elsewhere == 0u);
    CHECK(next == gbuffer.texels.size());
}

void checkNear(const Vec3& value, const Vec3& expected, f32 tolerance)
{
    CAPTURE(value.x);
    CAPTURE(value.y);
    CAPTURE(value.z);
    CHECK(glm::length(value - expected) <= tolerance);
}

} // namespace

TEST_CASE("bake::packNormal: a unit vector comes back nearly the same")
{
    std::mt19937 random(1);
    std::uniform_real_distribution<f32> any(-1.0f, 1.0f);
    std::vector<Vec3> normals = {{1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
                                 {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f}};
    for (u32 i = 0; i < 10000; ++i)
    {
        normals.emplace_back(any(random), any(random), any(random));
    }
    f32 farthest = 0.0f;
    for (const Vec3& normal : normals)
    {
        farthest = std::max(farthest, glm::length(unpackNormal(packNormal(normal)) - glm::normalize(normal)));
    }
    CHECK(farthest < kay::math::radians(0.01f));
    // The length does not count, not even when its square is too small for a float.
    CHECK((packNormal(Vec3(3e-30f, 4e-30f, 0.0f)) == packNormal(Vec3(3.0f, 4.0f, 0.0f))));
}

TEST_CASE("bake::buildLightmapGBuffer: a flat rectangle has each texel where it is")
{
    // From 1.25 to 9.5 and from 2 to 6.75: the texels along three of the sides are covered in part.
    const SceneMesh mesh = flatQuad(15, 15, {1.25f, 2.0f}, {9.5f, 6.75f});
    const LightmapGBuffer gbuffer = gbufferOf(mesh);
    checkOrder(gbuffer);
    REQUIRE(gbuffer.pages.size() == 1u);
    CHECK(gbuffer.texels.size() == 9u * 5u);
    for (const LightmapTexel& texel : gbuffer.texels)
    {
        CAPTURE(texel.x);
        CAPTURE(texel.y);
        const f32 x = static_cast<f32>(texel.x);
        const f32 y = static_cast<f32>(texel.y);
        const f32 width = std::min(x + 1.0f, 9.5f) - std::max(x, 1.25f);
        const f32 height = std::min(y + 1.0f, 6.75f) - y;
        CHECK(texel.coveredFraction() == doctest::Approx(width * height).epsilon(0.001));
        // The center is always on the surface: the right side goes through that of its texels, or just short
        // of it, and then the centroid of the largest of the two pieces counts.
        if (texel.x < 9)
        {
            checkNear(texel.position, Vec3(x + 0.5f, y + 0.5f, 0.0f), 1e-4f);
        }
        else
        {
            CHECK(texel.position.x >= 9.0f);
            CHECK(texel.position.x <= 9.501f);
            CHECK(texel.position.y >= y);
            CHECK(texel.position.y <= y + 1.0f);
        }
        CHECK(texel.node == 0u);
        checkNear(unpackNormal(texel.normal), {0.0f, 0.0f, 1.0f}, 1e-4f);
        checkNear(unpackNormal(texel.geometricNormal), {0.0f, 0.0f, 1.0f}, 1e-4f);
    }
}

TEST_CASE("bake::buildLightmapGBuffer: the points and the normals follow the transform of the node")
{
    // A slope that rises with x, with normals of its own at the vertices.
    SceneMesh mesh = emptyMesh(15, 15);
    const Vec3 slope = glm::normalize(Vec3(-1.0f, 0.0f, 1.0f));
    const std::array<Vec3, 4> normals = {slope, glm::normalize(Vec3(0.2f, 0.1f, 1.0f)), slope,
                                         glm::normalize(Vec3(-0.5f, 0.3f, 1.0f))};
    const std::array<Vec2, 4> corners = {Vec2(1.0f, 1.0f), Vec2(7.0f, 1.0f), Vec2(7.0f, 7.0f),
                                         Vec2(1.0f, 7.0f)};
    for (usize i = 0; i < corners.size(); ++i)
    {
        addVertex(mesh, {corners[i].x, corners[i].y, corners[i].x}, normals[i], layoutUv(mesh, corners[i]));
    }
    addTriangle(mesh, 0, 1, 2);
    addTriangle(mesh, 0, 2, 3);

    Mat4 world(1.0f);
    bool mirrored = false;
    SUBCASE("turned")
    {
        world = glm::rotate(Mat4(1.0f), 0.7f, glm::normalize(Vec3(1.0f, 2.0f, 3.0f)));
    }
    SUBCASE("moved and scaled, not the same along each axis")
    {
        world = glm::scale(glm::translate(Mat4(1.0f), Vec3(10.0f, -3.0f, 5.0f)), Vec3(4.0f, 0.5f, 2.0f));
    }
    SUBCASE("mirrored")
    {
        world = glm::scale(glm::rotate(Mat4(1.0f), 0.4f, Vec3(0.0f, 1.0f, 0.0f)), Vec3(-1.0f, 2.0f, 1.0f));
        mirrored = true;
    }
    CHECK((glm::determinant(world) < 0.0f) == mirrored);

    const LightmapGBuffer gbuffer = gbufferOf(mesh, world);
    CHECK(gbuffer.texels.size() == 36u);
    // Two directions along the surface, and the side it is seen from.
    const Vec3 alongX = Vec3(world * kay::math::Vec4(1.0f, 0.0f, 1.0f, 0.0f));
    const Vec3 alongY = Vec3(world * kay::math::Vec4(0.0f, 1.0f, 0.0f, 0.0f));
    const Vec3 front = Vec3(world * kay::math::Vec4(slope, 0.0f));
    for (const LightmapTexel& texel : gbuffer.texels)
    {
        CAPTURE(texel.x);
        CAPTURE(texel.y);
        const f32 x = static_cast<f32>(texel.x) + 0.5f;
        const f32 y = static_cast<f32>(texel.y) + 0.5f;
        checkNear(texel.position, Vec3(world * kay::math::Vec4(x, y, x, 1.0f)), 2e-3f);
        const Vec3 face = unpackNormal(texel.geometricNormal);
        CHECK(std::abs(glm::dot(face, glm::normalize(alongX))) < 1e-3f);
        CHECK(std::abs(glm::dot(face, glm::normalize(alongY))) < 1e-3f);
        CHECK(glm::dot(face, front) > 0.0f);
        // The normal of the mesh in this point, carried to the world.
        const f32 u = (x - 1.0f) / 6.0f;
        const f32 v = (y - 1.0f) / 6.0f;
        const Vec3 inMesh = u >= v ? normals[0] * (1.0f - u) + normals[1] * (u - v) + normals[2] * v
                                   : normals[0] * (1.0f - v) + normals[2] * u + normals[3] * (v - u);
        const Vec3 normal = glm::normalize(kay::math::normalMatrix(world) * inMesh);
        checkNear(unpackNormal(texel.normal), normal, 1e-3f);
        CHECK(glm::dot(unpackNormal(texel.normal), face) > 0.0f);
    }
}

TEST_CASE("bake::buildLightmapGBuffer: a strip thinner than a texel has all of its texels")
{
    SUBCASE("along a row, away from the centers")
    {
        const SceneMesh mesh = flatQuad(51, 4, {1.0f, 1.1f}, {39.0f, 1.15f});
        const LightmapGBuffer gbuffer = gbufferOf(mesh);
        CHECK(gbuffer.texels.size() == 38u);
        CHECK(coverageOf(gbuffer) == doctest::Approx(38.0 * 0.05).epsilon(0.01));
        for (const LightmapTexel& texel : gbuffer.texels)
        {
            CHECK(texel.y == 1u);
            // On the strip, not at the center of the texel, which is off it.
            CHECK(texel.position.y > 1.099f);
            CHECK(texel.position.y < 1.151f);
            CHECK(texel.position.x >= static_cast<f32>(texel.x));
            CHECK(texel.position.x <= static_cast<f32>(texel.x) + 1.0f);
        }
    }
    SUBCASE("a speck")
    {
        const SceneMesh mesh = flatQuad(8, 8, {3.2f, 4.7f}, {3.21f, 4.71f});
        const LightmapGBuffer gbuffer = gbufferOf(mesh);
        REQUIRE(gbuffer.texels.size() == 1u);
        CHECK(gbuffer.texels[0].x == 3u);
        CHECK(gbuffer.texels[0].y == 4u);
        CHECK(gbuffer.texels[0].coverage > 0u);
        checkNear(gbuffer.texels[0].position, {3.205f, 4.705f, 0.0f}, 0.01f);
    }
}

TEST_CASE("bake::buildLightmapGBuffer: the center comes before the largest piece and that before the others")
{
    // Three triangles of the plane z = their number in the texels of the first row.
    SceneMesh mesh = emptyMesh(15, 15);
    const auto add = [&mesh](f32 z, const Vec2& a, const Vec2& b, const Vec2& c)
    {
        u32 first = 0;
        for (const Vec2& corner : {a, b, c})
        {
            const u32 vertex = addVertex(mesh, {corner, z}, {0.0f, 0.0f, 1.0f}, layoutUv(mesh, corner));
            first = vertex - 2;
        }
        addTriangle(mesh, first, first + 1, first + 2);
    };
    // Texel (1, 1): the largest piece misses the center, which a thin one goes over.
    add(0.0f, {1.0f, 1.0f}, {1.95f, 1.0f}, {1.0f, 1.95f});
    add(1.0f, {1.4f, 1.55f}, {1.55f, 1.4f}, {1.6f, 1.6f});
    // Texel (4, 1): none goes over the center.
    add(2.0f, {4.0f, 1.0f}, {4.3f, 1.0f}, {4.0f, 1.3f});
    add(3.0f, {5.0f, 2.0f}, {4.3f, 2.0f}, {5.0f, 1.3f});
    const LightmapGBuffer gbuffer = gbufferOf(mesh);
    REQUIRE(gbuffer.texels.size() == 2u);
    const LightmapTexel* center = findTexel(gbuffer, 1, 1);
    REQUIRE(center != nullptr);
    checkNear(center->position, {1.5f, 1.5f, 1.0f}, 1e-3f);
    const LightmapTexel* piece = findTexel(gbuffer, 4, 1);
    REQUIRE(piece != nullptr);
    checkNear(piece->position, {5.0f - 0.7f / 3.0f, 2.0f - 0.7f / 3.0f, 3.0f}, 1e-3f);
    CHECK(piece->coveredFraction() == doctest::Approx(0.045 + 0.245).epsilon(0.005));
}

TEST_CASE("bake::buildLightmapGBuffer: whatever the triangle, its texels are those that it touches")
{
    std::mt19937 random(7);
    std::uniform_real_distribution<f32> any(0.0f, 1.0f);
    constexpr f32 kSide = 61.0f;
    u32 missed = 0;
    u32 outside = 0;
    u32 offCenter = 0;
    f64 worstArea = 0.0;
    for (u32 round = 0; round < 400; ++round)
    {
        // Large ones, small ones and slivers, turning either way.
        SceneMesh mesh = emptyMesh(64, 61);
        const f32 size = round % 4 == 0 ? kSide : (round % 4 == 1 ? 3.0f : 0.5f);
        const Vec2 from(any(random) * (kSide - size), any(random) * (kSide - size));
        std::array<Vec2, 3> corners;
        for (Vec2& corner : corners)
        {
            corner = from + Vec2(any(random), any(random)) * size;
        }
        if (round % 4 == 3)
        {
            corners = {Vec2(any(random), any(random)) * kSide, Vec2(any(random), any(random)) * kSide,
                       Vec2(0.0f)};
            corners[2] = (corners[0] + corners[1]) * 0.5f + Vec2(0.01f, 0.01f);
        }
        for (Vec2& corner : corners)
        {
            const std::array<u16, 2> uv = layoutUv(mesh, corner);
            corner = texelsOf(mesh, uv);
            addVertex(mesh, {corner, 0.0f}, {0.0f, 0.0f, 1.0f}, uv);
        }
        addTriangle(mesh, 0, 1, 2);
        const auto doubleArea = [](const Vec2& a, const Vec2& b, const Vec2& c)
        {
            return (static_cast<f64>(b.x) - static_cast<f64>(a.x)) *
                       (static_cast<f64>(c.y) - static_cast<f64>(a.y)) -
                   (static_cast<f64>(b.y) - static_cast<f64>(a.y)) *
                       (static_cast<f64>(c.x) - static_cast<f64>(a.x));
        };
        const f64 area = doubleArea(corners[0], corners[1], corners[2]);
        if (std::abs(area) < 1e-4)
        {
            continue;
        }
        // The smallest of the three weights of a point: negative outside.
        const auto inside = [&](const Vec2& point)
        {
            return std::min({doubleArea(corners[0], corners[1], point),
                             doubleArea(corners[1], corners[2], point),
                             doubleArea(corners[2], corners[0], point)},
                            [area](f64 a, f64 b) { return a / area < b / area; }) /
                   area;
        };

        const LightmapGBuffer gbuffer = gbufferOf(mesh);
        checkOrder(gbuffer);
        std::vector<const LightmapTexel*> grid(64u * 64u, nullptr);
        for (const LightmapTexel& texel : gbuffer.texels)
        {
            grid[usize{texel.y} * 64 + texel.x] = &texel;
            const Vec2 corner(static_cast<f32>(texel.x), static_cast<f32>(texel.y));
            const Vec2 place(texel.position);
            const bool inTexel = place.x >= corner.x - 1e-3f && place.y >= corner.y - 1e-3f &&
                                 place.x <= corner.x + 1.001f && place.y <= corner.y + 1.001f;
            outside += inTexel && inside(place) > -0.02 ? 0u : 1u;
            if (inside(corner + 0.5f) > 1e-3)
            {
                offCenter += glm::length(place - corner - 0.5f) < 1e-3f ? 0u : 1u;
            }
        }
        // The roundings of the coverage: a texel that the triangle only grazes has 1 of 65535.
        worstArea = std::max(worstArea, std::abs(coverageOf(gbuffer) - std::abs(area) * 0.5) /
                                            static_cast<f64>(gbuffer.texels.size()));
        for (u32 i = 0; i < 2000; ++i)
        {
            f32 u = any(random);
            f32 v = any(random);
            if (u + v > 1.0f)
            {
                u = 1.0f - u;
                v = 1.0f - v;
            }
            const Vec2 point = corners[0] + (corners[1] - corners[0]) * u + (corners[2] - corners[0]) * v;
            const Vec2 cell = glm::floor(point);
            // On the line between two texels the sample itself is rounded.
            if (glm::length(glm::round(point) - point) < 1e-4f ||
                std::abs(std::round(point.x) - point.x) < 1e-4f ||
                std::abs(std::round(point.y) - point.y) < 1e-4f)
            {
                continue;
            }
            missed += grid[static_cast<usize>(cell.y) * 64 + static_cast<usize>(cell.x)] != nullptr ? 0u : 1u;
        }
    }
    CHECK(missed == 0u);
    CHECK(outside == 0u);
    CHECK(offCenter == 0u);
    CHECK(worstArea < 2e-5);
}

TEST_CASE("bake::buildLightmapGBuffer: triangles without an area and levels of detail add nothing")
{
    SceneMesh mesh = flatQuad(15, 15, {1.0f, 1.0f}, {5.0f, 5.0f});
    const LightmapGBuffer before = gbufferOf(mesh);
    REQUIRE(before.texels.size() == 16u);

    const Vec3 up(0.0f, 0.0f, 1.0f);
    // No area on the layout: a line across it, and a point.
    addTriangle(mesh, 0, 2, 2);
    const u32 a = addVertex(mesh, {0.0f, 0.0f, 0.0f}, up, layoutUv(mesh, {6.0f, 6.0f}));
    const u32 b = addVertex(mesh, {1.0f, 0.0f, 0.0f}, up, layoutUv(mesh, {9.0f, 9.0f}));
    const u32 c = addVertex(mesh, {0.0f, 1.0f, 0.0f}, up, layoutUv(mesh, {6.0f, 6.0f}));
    addTriangle(mesh, a, b, c);
    // No area in space: its three vertices are on a line.
    const u32 d = addVertex(mesh, {2.0f, 0.0f, 0.0f}, up, layoutUv(mesh, {6.0f, 9.0f}));
    const u32 e = addVertex(mesh, {3.0f, 0.0f, 0.0f}, up, layoutUv(mesh, {9.0f, 6.0f}));
    addTriangle(mesh, b, d, e);
    // The indices after those of the parts are levels of detail.
    mesh.indices.insert(mesh.indices.end(), {a, d, e, a, e, c});
    const LightmapGBuffer after = gbufferOf(mesh);
    CHECK((after.texels == before.texels));
}

TEST_CASE("bake::buildLightmapGBuffer: a node flattened by its transform has no texels")
{
    SceneAsset asset;
    asset.meshes.push_back(flatQuad(15, 15, {1.0f, 1.0f}, {7.0f, 7.0f}));
    addNode(asset, 0, glm::scale(Mat4(1.0f), Vec3(1.0f, 0.0f, 1.0f)));
    addNode(asset, 0);
    const kay::tests::ExpectedErrors expected; // the warning
    const LightmapGBuffer gbuffer = buildLightmapGBuffer(atlasOf(asset), asset, nullptr);
    CHECK(gbuffer.texels.size() == 36u);
    CHECK(std::ranges::all_of(gbuffer.texels, [](const LightmapTexel& texel) { return texel.node == 1u; }));
}

TEST_CASE("bake::buildLightmapGBuffer: many nodes on many pages with any number of threads")
{
    // Rectangles and spheres that kay-cook would unwrap, each placed several times.
    SceneAsset asset;
    for (u32 i = 0; i < 12; ++i)
    {
        const f32 width = 20.0f + static_cast<f32>(i * 13 % 50);
        const f32 height = 15.0f + static_cast<f32>(i * 29 % 60);
        asset.meshes.push_back(flatQuad(static_cast<u32>(width) + 2, static_cast<u32>(height) + 2,
                                        {1.0f, 1.0f}, {width + 0.3f, height + 0.7f}));
    }
    SceneMesh ball;
    const kay::assets::Mesh sphere = kay::assets::makeSphere(1.0f, 32, 16);
    ball.vertices = sphere.vertices;
    ball.indices.assign(sphere.indices.begin(), sphere.indices.end());
    ball.parts.emplace_back().indexCount = static_cast<u32>(ball.indices.size());
    ball.bounds = sphere.bounds;
    kay::import::LightmapUnwrapOptions options;
    options.texelsPerUnit = 30.0f;
    REQUIRE((kay::import::unwrapLightmap(ball, options) == kay::import::LightmapLayoutSource::Computed));
    const u32 ballMesh = static_cast<u32>(asset.meshes.size());
    asset.meshes.push_back(ball);
    for (u32 i = 0; i < 60; ++i)
    {
        addNode(asset, i % static_cast<u32>(asset.meshes.size()),
                glm::translate(Mat4(1.0f), Vec3(static_cast<f32>(i) * 10.0f, 0.0f, 0.0f)));
        if (i % 7 == 0)
        {
            addNode(asset, kay::assets::kNoIndex);
        }
    }
    const LightmapAtlas atlas = atlasOf(asset, 256);
    REQUIRE(atlas.pages.size() > 2u);
    const LightmapGBuffer serial = buildLightmapGBuffer(atlas, asset, nullptr);
    checkOrder(serial);
    REQUIRE(serial.pages.size() == atlas.pages.size());

    // Each texel is in the region of its node. All of them are in order and none is there twice (checkOrder),
    // so no two nodes have the same one.
    u32 elsewhere = 0;
    u32 balls = 0;
    u32 offBall = 0;
    std::vector<f64> covered(asset.nodes.size(), 0.0);
    for (const LightmapTexel& texel : serial.texels)
    {
        const kay::bake::LightmapRegion& region = atlas.regions[texel.node];
        const bool inRegion = texel.page == region.page && texel.x >= region.x && texel.y >= region.y &&
                              texel.x < region.x + region.width && texel.y < region.y + region.height;
        elsewhere += inRegion ? 0u : 1u;
        covered[texel.node] += static_cast<f64>(texel.coveredFraction());
        if (asset.nodes[texel.node].mesh == ballMesh)
        {
            ++balls;
            const Vec3 center(asset.nodes[texel.node].worldTransform[12], 0.0f, 0.0f);
            const Vec3 out = texel.position - center;
            const bool onBall = std::abs(glm::length(out) - 1.0f) < 0.03f &&
                                glm::dot(glm::normalize(out), unpackNormal(texel.normal)) > 0.999f &&
                                glm::dot(glm::normalize(out), unpackNormal(texel.geometricNormal)) > 0.98f;
            offBall += onBall ? 0u : 1u;
        }
    }
    CHECK(elsewhere == 0u);
    CHECK(balls > 0u);
    CHECK(offBall == 0u);
    for (usize i = 0; i < asset.nodes.size(); ++i)
    {
        CAPTURE(i);
        CHECK((covered[i] > 0.0) == atlas.regions[i].isValid());
        if (asset.nodes[i].mesh == ballMesh)
        {
            // The area of the sphere at 30 x 30 texels per unit: the layout hardly stretches it.
            const f64 expected = 4.0 * 3.14159 * 30.0 * 30.0;
            CHECK(covered[i] > expected * 0.9);
            CHECK(covered[i] < expected * 1.1);
        }
    }

    for (const u32 threads : {1u, 4u})
    {
        CAPTURE(threads);
        kay::JobSystemDesc desc;
        desc.threadCount = threads;
        std::optional<JobSystem> jobs = JobSystem::create(desc);
        REQUIRE(jobs.has_value());
        const LightmapGBuffer parallel = buildLightmapGBuffer(atlas, asset, &*jobs);
        CHECK((parallel.texels == serial.texels));
        CHECK((parallel.pages == serial.pages));
    }
}
