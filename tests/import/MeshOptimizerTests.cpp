// SPDX-License-Identifier: MIT
// import::optimizeMesh and isClosedPart.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <span>
#include <vector>

#include <doctest/doctest.h>
#include <meshoptimizer.h>

#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneMesh;
using kay::import::isClosedPart;
using kay::import::measureUvDensity;
using kay::import::optimizeMesh;

namespace
{

// Appends `source`, moved by `offset`, to `mesh` as a part.
void append(SceneMesh& mesh, const kay::assets::Mesh& source, u32 material = 0,
            const std::array<f32, 3>& offset = {0.0f, 0.0f, 0.0f})
{
    MeshPart part;
    part.firstIndex = static_cast<u32>(mesh.indices.size());
    part.indexCount = static_cast<u32>(source.indices.size());
    part.material = material;
    const auto base = static_cast<u32>(mesh.vertices.size());
    for (MeshVertex vertex : source.vertices)
    {
        for (usize axis = 0; axis < 3; ++axis)
        {
            vertex.position[axis] += offset[axis];
        }
        mesh.vertices.push_back(vertex);
    }
    for (const kay::u16 index : source.indices)
    {
        mesh.indices.push_back(base + index);
    }
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
}

[[nodiscard]] SceneMesh sceneMesh(const kay::assets::Mesh& source)
{
    SceneMesh mesh;
    append(mesh, source);
    return mesh;
}

using Triangle = std::array<std::array<f32, 12>, 3>;

// The triangles of a range of indices with all the numbers of their vertices, each starting from its smallest
// corner, sorted: two meshes with the same list draw the same triangles, whatever their order.
[[nodiscard]] std::vector<Triangle> trianglesOf(const SceneMesh& mesh, u32 firstIndex, u32 indexCount)
{
    std::vector<Triangle> triangles;
    for (u32 first = firstIndex; first < firstIndex + indexCount; first += 3)
    {
        Triangle triangle{};
        for (usize corner = 0; corner < 3; ++corner)
        {
            std::memcpy(triangle[corner].data(), &mesh.vertices[mesh.indices[first + corner]],
                        sizeof(MeshVertex));
        }
        std::ranges::rotate(triangle, std::ranges::min_element(triangle));
        triangles.push_back(triangle);
    }
    std::ranges::sort(triangles);
    return triangles;
}

// The vertices that a GPU with a cache of 16 transforms for each triangle.
[[nodiscard]] f32 missesPerTriangle(const SceneMesh& mesh, const MeshPart& part)
{
    return meshopt_analyzeVertexCache(mesh.indices.data() + part.firstIndex, part.indexCount,
                                      mesh.vertices.size(), 16, 0, 0)
        .acmr;
}

// Puts the triangles in an order that no cache likes: far ones after each other.
void scatterTriangles(SceneMesh& mesh)
{
    const std::vector<u32> old = mesh.indices;
    const usize count = old.size() / 3;
    const usize step = count / 2 + 1; // coprime with the count for the meshes used here
    for (usize i = 0; i < count; ++i)
    {
        std::copy_n(old.begin() + static_cast<std::ptrdiff_t>(i * step % count * 3), 3,
                    mesh.indices.begin() + static_cast<std::ptrdiff_t>(i * 3));
    }
}

} // namespace

TEST_CASE("import::optimizeMesh: the same triangles, in an order that transforms fewer vertices")
{
    SceneMesh mesh;
    append(mesh, kay::assets::makeSphere(0.5f, 48, 24), 0);
    append(mesh, kay::assets::makeSphere(0.25f, 32, 16), 1, {2.0f, 0.0f, 0.0f});
    scatterTriangles(mesh);
    // The scattering mixes the two parts: one part for all, so that it can be compared.
    mesh.parts.resize(1);
    mesh.parts[0].indexCount = static_cast<u32>(mesh.indices.size());
    kay::assets::computeBounds(mesh);
    const SceneMesh before = mesh;

    optimizeMesh(mesh);
    REQUIRE(mesh.parts.size() == 1);
    const MeshPart& part = mesh.parts[0];
    CHECK(part.firstIndex == 0);
    REQUIRE(part.indexCount == before.parts[0].indexCount);
    CHECK((trianglesOf(mesh, 0, part.indexCount) == trianglesOf(before, 0, part.indexCount)));
    CHECK((part.bounds == before.parts[0].bounds));
    CHECK((mesh.bounds == before.bounds));

    const f32 missesBefore = missesPerTriangle(before, before.parts[0]);
    const f32 missesAfter = missesPerTriangle(mesh, part);
    CAPTURE(missesBefore);
    CAPTURE(missesAfter);
    CHECK(missesAfter < 0.5f * missesBefore);
    CHECK(missesAfter < 0.85f);

    // The first triangles use the first vertices.
    u32 next = 0;
    for (const u32 index : std::span(mesh.indices).first(part.indexCount))
    {
        CHECK(index <= next);
        next = std::max(next, index + 1);
    }
    CHECK(next == mesh.vertices.size());

    // The same input gives the same output, and so does the output itself as far as it can.
    SceneMesh again = before;
    optimizeMesh(again);
    CHECK((again.indices == mesh.indices));
}

TEST_CASE("import::optimizeMesh: equal vertices become one, unused ones go")
{
    // A square of two triangles with six vertices, two of them twice, and one that nothing uses.
    SceneMesh mesh;
    const auto vertexAt = [](f32 x, f32 y)
    {
        MeshVertex vertex{};
        vertex.position = {x, y, 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        return vertex;
    };
    mesh.vertices = {vertexAt(9.0f, 9.0f), vertexAt(0.0f, 0.0f), vertexAt(1.0f, 0.0f), vertexAt(1.0f, 1.0f),
                     vertexAt(0.0f, 0.0f), vertexAt(1.0f, 1.0f), vertexAt(0.0f, 1.0f)};
    mesh.indices = {1, 2, 3, 4, 5, 6};
    MeshPart part;
    part.indexCount = 6;
    mesh.parts.push_back(part);
    const std::vector<Triangle> before = trianglesOf(mesh, 0, 6);
    optimizeMesh(mesh);
    CHECK(mesh.vertices.size() == 4);
    CHECK((trianglesOf(mesh, 0, 6) == before));
    CHECK(mesh.bounds.max.x == 1.0f);

    // Two that only the lightmap keeps apart stay two, each with its own place.
    SceneMesh cut;
    cut.vertices = {vertexAt(0.0f, 0.0f), vertexAt(1.0f, 0.0f), vertexAt(1.0f, 1.0f),
                    vertexAt(0.0f, 0.0f), vertexAt(1.0f, 1.0f), vertexAt(0.0f, 1.0f)};
    cut.indices = {0, 1, 2, 3, 4, 5};
    cut.parts.push_back(part);
    cut.lightmap.width = 16;
    cut.lightmap.height = 16;
    cut.lightmap.uvs = {{1, 1}, {9, 1}, {9, 9}, {1, 1}, {20, 9}, {1, 9}};
    optimizeMesh(cut);
    CHECK(cut.vertices.size() == 5);
    REQUIRE(cut.lightmap.uvs.size() == 5);
    std::vector<std::array<kay::u16, 2>> corners;
    for (usize i = 0; i < 5; ++i)
    {
        if (cut.vertices[i].position == std::array<f32, 3>{1.0f, 1.0f, 0.0f})
        {
            corners.push_back(cut.lightmap.uvs[i]);
        }
    }
    std::ranges::sort(corners);
    CHECK((corners == std::vector<std::array<kay::u16, 2>>{{9, 9}, {20, 9}}));

    // Nothing at all is fine too.
    SceneMesh empty;
    optimizeMesh(empty);
    CHECK(empty.vertices.empty());
}

TEST_CASE("import::optimizeMesh: levels of detail with fewer triangles and a true error")
{
    constexpr f32 kRadius = 0.5f;
    SceneMesh mesh;
    append(mesh, kay::assets::makeSphere(kRadius, 128, 64), 0);
    append(mesh, kay::assets::makeCube(1.0f), 1, {3.0f, 0.0f, 0.0f});
    optimizeMesh(mesh);
    REQUIRE(mesh.parts.size() == 2);

    const MeshPart& sphere = mesh.parts[0];
    REQUIRE(sphere.lodCount >= 3);
    u32 previousCount = sphere.indexCount;
    f32 previousError = 0.0f;
    u32 end = mesh.parts[1].firstIndex + mesh.parts[1].indexCount;
    for (u32 i = 0; i < sphere.lodCount; ++i)
    {
        CAPTURE(i);
        const kay::assets::MeshLod& lod = sphere.lods[i];
        CHECK(lod.firstIndex == end); // the levels follow the full parts, one after the other
        end += lod.indexCount;
        CHECK(lod.indexCount % 3 == 0);
        CHECK(static_cast<f32>(lod.indexCount) <= 0.75f * static_cast<f32>(previousCount));
        CHECK(lod.error >= previousError);
        CHECK(lod.error < 0.1f);
        previousCount = lod.indexCount;
        previousError = lod.error;

        // The middle of a triangle is where it is the farthest inside the sphere it stands for.
        f32 farthest = 0.0f;
        for (u32 first = lod.firstIndex; first < lod.firstIndex + lod.indexCount; first += 3)
        {
            kay::math::Vec3 middle(0.0f);
            for (u32 corner = 0; corner < 3; ++corner)
            {
                const std::array<f32, 3>& p = mesh.vertices[mesh.indices[first + corner]].position;
                middle += kay::math::Vec3(p[0], p[1], p[2]) / 3.0f;
            }
            farthest = std::max(farthest, kRadius - glm::length(middle));
        }
        CAPTURE(farthest);
        CAPTURE(lod.error);
        CHECK(farthest < 2.0f * lod.error);
    }
    CHECK(end == mesh.indices.size());
    // A cube has nothing to take away.
    CHECK(mesh.parts[1].lodCount == 0);

    kay::import::MeshOptimizerOptions options;
    options.levelsOfDetail = false;
    options.closedParts = false;
    SceneMesh plain = sceneMesh(kay::assets::makeSphere(kRadius, 128, 64));
    optimizeMesh(plain, options);
    CHECK(plain.parts[0].lodCount == 0);
    CHECK(plain.indices.size() == plain.parts[0].indexCount);
    CHECK_FALSE(plain.parts[0].closed);
}

TEST_CASE("import::measureUvDensity: how many times the image repeats along a meter")
{
    // The image is whole on each face of a cube of half a meter.
    SceneMesh mesh = sceneMesh(kay::assets::makeCube(0.5f));
    CHECK(measureUvDensity(mesh, mesh.parts[0]) == doctest::Approx(2.0f));
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.uv = {vertex.uv[0] * 3.0f, vertex.uv[1] * 3.0f};
    }
    CHECK(measureUvDensity(mesh, mesh.parts[0]) == doctest::Approx(6.0f));

    // The face where it is most stretched decides, when it is large enough.
    const usize faces = mesh.vertices.size() / 4;
    REQUIRE(faces == 6);
    for (usize i = 0; i < 4; ++i)
    {
        mesh.vertices[i].uv = {mesh.vertices[i].uv[0] / 3.0f, mesh.vertices[i].uv[1] / 3.0f};
    }
    CHECK(measureUvDensity(mesh, mesh.parts[0]) == doctest::Approx(2.0f));
    // And not when it is one in a hundred of the area.
    SceneMesh many = sceneMesh(kay::assets::makeCube(0.5f));
    for (u32 i = 0; i < 20; ++i)
    {
        append(many, kay::assets::makeCube(0.5f), 0, {static_cast<f32>(i), 0.0f, 0.0f});
    }
    many.parts.resize(1);
    many.parts[0].indexCount = static_cast<u32>(many.indices.size());
    for (usize i = 0; i < 4; ++i)
    {
        many.vertices[i].uv = {many.vertices[i].uv[0] / 3.0f, many.vertices[i].uv[1] / 3.0f};
    }
    CHECK(measureUvDensity(many, many.parts[0]) == doctest::Approx(2.0f));

    // A face on a single point of the image does not count, and a mesh of them has no density.
    for (usize i = 0; i < 4; ++i)
    {
        mesh.vertices[i].uv = {0.25f, 0.5f};
    }
    CHECK(measureUvDensity(mesh, mesh.parts[0]) == doctest::Approx(6.0f));
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.uv = {0.25f, 0.5f};
    }
    CHECK(measureUvDensity(mesh, mesh.parts[0]) == 0.0f);

    // optimizeMesh writes it.
    SceneMesh cube = sceneMesh(kay::assets::makeCube(0.5f));
    optimizeMesh(cube);
    CHECK(cube.parts[0].uvDensity == doctest::Approx(2.0f));
}

TEST_CASE("import::isClosedPart: solids seen from outside, and nothing else")
{
    const auto isClosed = [](const SceneMesh& mesh)
    {
        return isClosedPart(mesh, mesh.parts[0]);
    };
    const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);

    // Faces that share only the places of their vertices, and poles with triangles of no area.
    CHECK(isClosed(sceneMesh(cube)));
    CHECK(isClosed(sceneMesh(kay::assets::makeSphere(0.5f, 16, 8))));

    // Two solids in one part, apart or one inside the other.
    for (const f32 distance : {3.0f, 0.1f})
    {
        SceneMesh two = sceneMesh(cube);
        append(two, cube, 0, {distance, 0.0f, 0.0f});
        two.parts.resize(1);
        two.parts[0].indexCount *= 2;
        CHECK(isClosed(two));
    }

    SUBCASE("without a triangle it is open")
    {
        SceneMesh open = sceneMesh(cube);
        open.parts[0].indexCount -= 3;
        CHECK_FALSE(isClosed(open));
    }
    SUBCASE("a single square is open")
    {
        SceneMesh square = sceneMesh(cube);
        square.parts[0].indexCount = 6;
        CHECK_FALSE(isClosed(square));
    }
    SUBCASE("with one triangle turned around its edges do not agree")
    {
        SceneMesh mixed = sceneMesh(cube);
        std::swap(mixed.indices[0], mixed.indices[1]);
        CHECK_FALSE(isClosed(mixed));
    }
    SUBCASE("inside out it shows its inside, as a room does")
    {
        SceneMesh room = sceneMesh(cube);
        for (usize first = 0; first < room.indices.size(); first += 3)
        {
            std::swap(room.indices[first], room.indices[first + 1]);
        }
        CHECK_FALSE(isClosed(room));
        // Also next to a larger solid, which alone would make the sum of the volumes positive.
        append(room, kay::assets::makeCube(4.0f), 0, {10.0f, 0.0f, 0.0f});
        room.parts.resize(1);
        room.parts[0].indexCount = static_cast<u32>(room.indices.size());
        CHECK_FALSE(isClosed(room));
    }
    SUBCASE("two solids that share an edge are not told apart")
    {
        SceneMesh touching = sceneMesh(cube);
        append(touching, cube, 0, {1.0f, 1.0f, 0.0f});
        touching.parts.resize(1);
        touching.parts[0].indexCount *= 2;
        CHECK_FALSE(isClosed(touching));
    }
    SUBCASE("optimizeMesh marks the parts")
    {
        SceneMesh mesh = sceneMesh(cube);
        append(mesh, cube, 1, {3.0f, 0.0f, 0.0f});
        mesh.parts[1].indexCount -= 6;
        optimizeMesh(mesh);
        CHECK(mesh.parts[0].closed);
        CHECK_FALSE(mesh.parts[1].closed);
    }
}
