// SPDX-License-Identifier: MIT
// Procedural meshes, without a GPU: the winding and the uv decide what the GPU culls and how textures look.
#include <array>
#include <cmath>
#include <map>
#include <utility>

#include <doctest/doctest.h>

#include "kay/assets/Mesh.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::Mesh;
using kay::assets::MeshVertex;
using kay::math::Vec3;
using Vector3 = std::array<f32, 3>;

[[nodiscard]] Vector3 subtract(const Vector3& a, const Vector3& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

[[nodiscard]] Vector3 cross(const Vector3& a, const Vector3& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

[[nodiscard]] f32 dot(const Vector3& a, const Vector3& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

} // namespace

TEST_CASE("assets::makeCube: 24 vertices on the faces of the cube and 36 indices")
{
    const Mesh cube = kay::assets::makeCube(2.0f);
    REQUIRE(cube.vertices.size() == 24);
    REQUIRE(cube.indices.size() == 36);
    for (const kay::u16 index : cube.indices)
    {
        CHECK(index < cube.vertices.size());
    }
    for (const MeshVertex& vertex : cube.vertices)
    {
        // Every coordinate is on a face of the cube from -1 to 1, and the vertex lies on its own face.
        for (const f32 coordinate : vertex.position)
        {
            CHECK(std::abs(coordinate) == doctest::Approx(1.0f));
        }
        CHECK(dot(vertex.normal, vertex.normal) == doctest::Approx(1.0f));
        CHECK(dot(vertex.position, vertex.normal) == doctest::Approx(1.0f));
        for (const f32 coordinate : vertex.uv)
        {
            CHECK((coordinate == 0.0f || coordinate == 1.0f));
        }
    }
    CHECK(cube.bounds.min == Vec3(-1.0f));
    CHECK(cube.bounds.max == Vec3(1.0f));
}

TEST_CASE("assets::makeCube: front faces are counter-clockwise seen from outside")
{
    const Mesh cube = kay::assets::makeCube();
    for (usize triangle = 0; triangle < cube.indices.size() / 3; ++triangle)
    {
        const MeshVertex& a = cube.vertices[cube.indices[triangle * 3]];
        const MeshVertex& b = cube.vertices[cube.indices[triangle * 3 + 1]];
        const MeshVertex& c = cube.vertices[cube.indices[triangle * 3 + 2]];
        // Counter-clockwise around the normal: the right-handed cross product points the same way.
        const Vector3 faceNormal = cross(subtract(b.position, a.position), subtract(c.position, a.position));
        CAPTURE(triangle);
        CHECK(dot(faceNormal, a.normal) > 0.0f);
        CHECK(b.normal == a.normal);
        CHECK(c.normal == a.normal);
    }
}

TEST_CASE("assets::makeCube: the image is upright on the side faces")
{
    const Mesh cube = kay::assets::makeCube();
    for (const MeshVertex& vertex : cube.vertices)
    {
        if (vertex.normal[1] != 0.0f)
        {
            continue; // top and bottom faces
        }
        // The top edge of the image (v = 0) is the top edge of the face.
        CAPTURE(vertex.position[0]);
        CAPTURE(vertex.position[2]);
        CHECK((vertex.uv[1] == 0.0f) == (vertex.position[1] > 0.0f));
    }
}

TEST_CASE("assets::makeCube: tangents follow u, and the bitangent points to the top of the image")
{
    static_assert(sizeof(MeshVertex) == 48);
    const f32 size = 2.0f;
    const Mesh cube = kay::assets::makeCube(size);
    // Each face has four vertices of its own, in order, so the first and third are opposite corners.
    for (usize face = 0; face < cube.vertices.size() / 4; ++face)
    {
        const MeshVertex& a = cube.vertices[face * 4];
        const MeshVertex& c = cube.vertices[face * 4 + 2];
        const Vector3 tangent = {a.tangent[0], a.tangent[1], a.tangent[2]};
        CAPTURE(face);
        CHECK(dot(tangent, tangent) == doctest::Approx(1.0f));
        CHECK(dot(tangent, a.normal) == doctest::Approx(0.0f));
        CHECK(a.tangent[3] == 1.0f);
        CHECK(c.tangent == a.tangent);
        // As in glTF: the tangent grows with u, and cross(normal, tangent) * w grows towards smaller v.
        const Vector3 bitangent = cross(a.normal, tangent);
        const Vector3 diagonal = subtract(c.position, a.position);
        CHECK(dot(diagonal, tangent) == doctest::Approx((c.uv[0] - a.uv[0]) * size));
        CHECK(dot(diagonal, bitangent) == doctest::Approx(-(c.uv[1] - a.uv[1]) * size));
    }
}

TEST_CASE("assets::makeSphere: the normals are the directions from the center, the tangents follow u")
{
    const f32 radius = 2.5f;
    constexpr u32 kSlices = 12;
    constexpr u32 kStacks = 7;
    const Mesh sphere = kay::assets::makeSphere(radius, kSlices, kStacks);
    REQUIRE(sphere.vertices.size() == usize{kSlices + 1} * (kStacks + 1));
    for (usize i = 0; i < sphere.vertices.size(); ++i)
    {
        const MeshVertex& vertex = sphere.vertices[i];
        CAPTURE(i);
        CHECK(dot(vertex.normal, vertex.normal) == doctest::Approx(1.0f));
        for (usize axis = 0; axis < 3; ++axis)
        {
            CHECK(vertex.position[axis] == doctest::Approx(radius * vertex.normal[axis]));
        }
        const Vector3 tangent = {vertex.tangent[0], vertex.tangent[1], vertex.tangent[2]};
        CHECK(dot(tangent, tangent) == doctest::Approx(1.0f));
        CHECK(std::abs(dot(tangent, vertex.normal)) < 1e-6f);
        CHECK(vertex.tangent[3] == 1.0f);
        // Row by row from the top, each row from the back around through the front to the back again.
        const auto slice = static_cast<u32>(i % (kSlices + 1));
        const auto stack = static_cast<u32>(i / (kSlices + 1));
        CHECK(vertex.uv[0] == doctest::Approx(static_cast<f32>(slice) / kSlices));
        CHECK(vertex.uv[1] == doctest::Approx(static_cast<f32>(stack) / kStacks));

        // As in glTF: the tangent grows with u, and cross(normal, tangent) * w towards smaller v.
        if (slice < kSlices && stack > 0 && stack < kStacks)
        {
            const Vector3 toNext = subtract(sphere.vertices[i + 1].position, vertex.position);
            const Vector3 toAbove = subtract(sphere.vertices[i - (kSlices + 1)].position, vertex.position);
            CHECK(dot(toNext, tangent) > 0.0f);
            CHECK(dot(toAbove, cross(vertex.normal, tangent)) > 0.0f);
        }
    }
    // The middle of the image is in front, its right half on the right, and its upper edge the top pole.
    const Mesh coarse = kay::assets::makeSphere(1.0f, 8, 4);
    const MeshVertex& front = coarse.vertices[9 * 2 + 4];
    CHECK((front.uv == std::array<f32, 2>{0.5f, 0.5f}));
    CHECK(front.normal[2] == doctest::Approx(1.0f));
    const MeshVertex& right = coarse.vertices[9 * 2 + 6];
    CHECK((right.uv == std::array<f32, 2>{0.75f, 0.5f}));
    CHECK(right.normal[0] == doctest::Approx(1.0f));
    CHECK((sphere.vertices.front().normal == Vector3{0.0f, 1.0f, 0.0f}));
    CHECK((sphere.vertices.back().normal == Vector3{0.0f, -1.0f, 0.0f}));

    // The box of the vertices: with a vertex on each axis, that of the sphere; with few of them, a smaller
    // one, which still reaches the poles.
    const Mesh ball = kay::assets::makeSphere(radius, 64, 32);
    for (Vec3::length_type axis = 0; axis < 3; ++axis)
    {
        CAPTURE(axis);
        CHECK(ball.bounds.min[axis] == doctest::Approx(-radius));
        CHECK(ball.bounds.max[axis] == doctest::Approx(radius));
    }
    kay::math::Aabb expected;
    for (const MeshVertex& vertex : sphere.vertices)
    {
        expected.expand(Vec3(vertex.position[0], vertex.position[1], vertex.position[2]));
    }
    CHECK((sphere.bounds == expected));
    CHECK(sphere.bounds.max.y == doctest::Approx(radius));
}

TEST_CASE("assets::makeSphere: a closed surface of triangles that face outwards")
{
    for (const auto& [slices, stacks] : {std::pair<u32, u32>{3, 2}, {12, 7}, {64, 32}})
    {
        CAPTURE(slices);
        CAPTURE(stacks);
        const Mesh sphere = kay::assets::makeSphere(0.5f, slices, stacks);
        // Two triangles for each cell, one for those at the poles.
        REQUIRE(sphere.indices.size() == usize{slices} * (stacks - 1) * 2 * 3);
        // How many more times each edge is walked one way than the other, between points, not vertices: those
        // repeated where the edges of the image meet are the same point.
        std::map<std::pair<Vector3, Vector3>, int> edges;
        usize outwards = 0;
        for (usize triangle = 0; triangle < sphere.indices.size() / 3; ++triangle)
        {
            std::array<Vector3, 3> corners{};
            for (usize corner = 0; corner < 3; ++corner)
            {
                REQUIRE(sphere.indices[triangle * 3 + corner] < sphere.vertices.size());
                corners[corner] = sphere.vertices[sphere.indices[triangle * 3 + corner]].position;
            }
            const Vector3 faceNormal =
                cross(subtract(corners[1], corners[0]), subtract(corners[2], corners[0]));
            // Counter-clockwise from outside, and not a line: its normal points away from the center.
            outwards += dot(faceNormal, corners[0]) > 1e-9f ? 1u : 0u;
            for (usize corner = 0; corner < 3; ++corner)
            {
                const Vector3& from = corners[corner];
                const Vector3& to = corners[(corner + 1) % 3];
                from < to ? ++edges[{from, to}] : --edges[{to, from}];
            }
        }
        CHECK(outwards == sphere.indices.size() / 3);
        // Closed: the triangles on the two sides of an edge walk it in opposite directions.
        usize open = 0;
        for (const auto& [edge, balance] : edges)
        {
            open += balance != 0 ? 1u : 0u;
        }
        CHECK(open == 0);
        // Euler: a sphere has 3/2 edges for each triangle.
        CHECK(edges.size() == sphere.indices.size() / 2);
    }
}
