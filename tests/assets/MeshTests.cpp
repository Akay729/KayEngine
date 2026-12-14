// SPDX-License-Identifier: MIT
// Procedural meshes, without a GPU: the winding and the uv decide what the GPU culls and how textures look.
#include <array>
#include <cmath>

#include <doctest/doctest.h>

#include "kay/assets/Mesh.h"
#include "kay/core/Types.h"

namespace
{

using kay::f32;
using kay::usize;
using kay::assets::Mesh;
using kay::assets::MeshVertex;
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
