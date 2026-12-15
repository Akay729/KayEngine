// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"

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
    math::Aabb bounds;        // around the vertices
};

// A cube centered on the origin, with sides `size` long. Each face has four vertices of its own, so it gets
// its own normal, tangent and the whole texture, upright when seen from outside (the top and bottom faces as
// seen from the front, +Z): 24 vertices and 36 indices.
[[nodiscard]] Mesh makeCube(f32 size = 1.0f);

// A sphere centered on the origin, made of `slices` wedges around the Y axis (at least 3) and `stacks` bands
// from one pole to the other (at least 2). Its normals are the sphere's, not the triangles': the direction
// from the center, so the shading is smooth. The image wraps around it once, upright: u grows to the right
// seen from outside, with the middle of the image in front (+Z) and its edges meeting at the back; v goes
// from the top pole (+Y) to the bottom one. The vertices where the edges meet and those at the poles are
// repeated, each with its uv and its tangent: (slices + 1) * (stacks + 1) in all, at most 65536.
[[nodiscard]] Mesh makeSphere(f32 radius = 0.5f, u32 slices = 64, u32 stacks = 32);

} // namespace kay::assets
