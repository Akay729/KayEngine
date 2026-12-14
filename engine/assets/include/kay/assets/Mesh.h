// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <vector>

#include "kay/core/Types.h"

namespace kay::assets
{

// One vertex of a mesh: 48 bytes without padding, the layout shaders read through the vertex buffer's GPU
// address (scalar layout, e.g. the Vertex struct of shaders/gbuffer.slang).
struct MeshVertex
{
    std::array<f32, 3> position; // meters, object space: right-handed, Y up
    std::array<f32, 3> normal;   // unit length
    std::array<f32, 2> uv;       // (0, 0) is the top-left corner of the image
    // The tangent space of normal maps, as in glTF: xyz is the unit direction in which u grows, and w (+1 or
    // -1) the handedness, so that cross(normal, xyz) * w points to the top of the image. All zero when the
    // mesh has no tangents: then its normal maps cannot be used.
    std::array<f32, 4> tangent;
};
static_assert(sizeof(MeshVertex) == 48, "shaders read vertices as 48 tightly packed bytes");

// Triangles whose front faces are counter-clockwise seen from outside, as in glTF.
struct Mesh
{
    std::vector<MeshVertex> vertices;
    std::vector<u16> indices; // three per triangle
};

// A cube centered on the origin, with sides `size` long. Each face has four vertices of its own, so it gets
// its own normal, tangent and the whole texture, upright when seen from outside (the top and bottom faces as
// seen from the front, +Z): 24 vertices and 36 indices.
[[nodiscard]] Mesh makeCube(f32 size = 1.0f);

} // namespace kay::assets
