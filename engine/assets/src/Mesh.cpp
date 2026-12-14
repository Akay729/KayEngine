// SPDX-License-Identifier: MIT
#include "kay/assets/Mesh.h"

#include <array>

namespace kay::assets
{
namespace
{

using Vector3 = std::array<f32, 3>;

// A face seen from outside: `right` and `up` are the directions of the image's x and y axes on it, with
// right × up = normal, so a quad that is counter-clockwise in (right, up) is counter-clockwise from outside.
// `right` is also the tangent, with handedness +1: normal × right = up, the top of the image.
struct CubeFace
{
    Vector3 normal;
    Vector3 right;
    Vector3 up;
};

constexpr std::array<CubeFace, 6> kCubeFaces = {{
    {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},   // +Z, front
    {{0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}, // -Z, back
    {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}},  // +X, right
    {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},  // -X, left
    {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},  // +Y, top: its top edge is at the back
    {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}, // -Y, bottom: its top edge is at the front
}};

// The corners of a face in the order top-left, bottom-left, bottom-right, top-right: x and y along `right`
// and `up`, then the matching uv.
struct FaceCorner
{
    f32 x;
    f32 y;
    f32 u;
    f32 v;
};

constexpr std::array<FaceCorner, 4> kFaceCorners = {{
    {-1.0f, 1.0f, 0.0f, 0.0f},
    {-1.0f, -1.0f, 0.0f, 1.0f},
    {1.0f, -1.0f, 1.0f, 1.0f},
    {1.0f, 1.0f, 1.0f, 0.0f},
}};

// Two counter-clockwise triangles over the corners above.
constexpr std::array<u16, 6> kFaceIndices = {0, 1, 2, 0, 2, 3};

} // namespace

Mesh makeCube(f32 size)
{
    const f32 half = size * 0.5f;
    Mesh mesh;
    mesh.vertices.reserve(kCubeFaces.size() * kFaceCorners.size());
    mesh.indices.reserve(kCubeFaces.size() * kFaceIndices.size());
    for (const CubeFace& face : kCubeFaces)
    {
        const auto first = static_cast<u16>(mesh.vertices.size());
        for (const FaceCorner& corner : kFaceCorners)
        {
            MeshVertex vertex{};
            for (usize axis = 0; axis < 3; ++axis)
            {
                vertex.position[axis] =
                    half * (face.normal[axis] + corner.x * face.right[axis] + corner.y * face.up[axis]);
            }
            vertex.normal = face.normal;
            vertex.uv = {corner.u, corner.v};
            vertex.tangent = {face.right[0], face.right[1], face.right[2], 1.0f};
            mesh.vertices.push_back(vertex);
        }
        for (const u16 index : kFaceIndices)
        {
            mesh.indices.push_back(static_cast<u16>(first + index));
        }
    }
    return mesh;
}

} // namespace kay::assets
