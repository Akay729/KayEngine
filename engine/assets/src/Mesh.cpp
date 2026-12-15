// SPDX-License-Identifier: MIT
#include "kay/assets/Mesh.h"

#include <array>
#include <cmath>
#include <limits>

#include "kay/core/Assert.h"
#include "kay/math/Math.h"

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

// A point of the unit circle.
struct CirclePoint
{
    f32 sine;
    f32 cosine;
};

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
    mesh.bounds.expand(math::Vec3(-half));
    mesh.bounds.expand(math::Vec3(half));
    return mesh;
}

Mesh makeSphere(f32 radius, u32 slices, u32 stacks)
{
    KAY_ASSERT_MSG(slices >= 3 && stacks >= 2, "makeSphere: at least 3 slices and 2 stacks");
    const usize vertexCount = (usize{slices} + 1) * (usize{stacks} + 1);
    KAY_ASSERT_MSG(vertexCount <= usize{std::numeric_limits<u16>::max()} + 1,
                   "makeSphere: too many vertices for 16-bit indices");
    Mesh mesh;
    mesh.vertices.reserve(vertexCount);
    mesh.indices.reserve(usize{slices} * (stacks - 1) * 6);

    // The angle from the top pole: exact at the poles, where the sine in single precision is not quite 0.
    const auto polar = [stacks](u32 stack)
    {
        if (stack == 0 || stack == stacks)
        {
            return CirclePoint{0.0f, stack == 0 ? 1.0f : -1.0f};
        }
        const f32 angle = math::kPi * static_cast<f32>(stack) / static_cast<f32>(stacks);
        return CirclePoint{std::sin(angle), std::cos(angle)};
    };
    // The angle around Y, from +Z towards +X: the first and the last vertex of a band are the same point.
    const auto around = [slices](u32 slice)
    {
        const f32 turn = static_cast<f32>(slice % slices) / static_cast<f32>(slices) - 0.5f;
        return CirclePoint{std::sin(2.0f * math::kPi * turn), std::cos(2.0f * math::kPi * turn)};
    };
    for (u32 stack = 0; stack <= stacks; ++stack)
    {
        const CirclePoint down = polar(stack);
        for (u32 slice = 0; slice <= slices; ++slice)
        {
            const CirclePoint side = around(slice);
            MeshVertex vertex{};
            vertex.normal = {down.sine * side.sine, down.cosine, down.sine * side.cosine};
            for (usize axis = 0; axis < 3; ++axis)
            {
                vertex.position[axis] = radius * vertex.normal[axis];
            }
            vertex.uv = {static_cast<f32>(slice) / static_cast<f32>(slices),
                         static_cast<f32>(stack) / static_cast<f32>(stacks)};
            // Horizontal, the way u grows, at the poles too; normal × tangent points up.
            vertex.tangent = {side.cosine, 0.0f, -side.sine, 1.0f};
            mesh.bounds.expand(math::Vec3(vertex.position[0], vertex.position[1], vertex.position[2]));
            mesh.vertices.push_back(vertex);
        }
    }

    for (u32 stack = 0; stack < stacks; ++stack)
    {
        for (u32 slice = 0; slice < slices; ++slice)
        {
            // Seen from outside, the corners of the cell in the order of kFaceCorners.
            const u32 topLeft = stack * (slices + 1) + slice;
            const u32 bottomLeft = topLeft + slices + 1;
            const std::array<u32, 4> corners = {topLeft, bottomLeft, bottomLeft + 1, topLeft + 1};
            // At a pole two of the corners are the same point, and one of the two triangles is nothing.
            const usize first = stack == stacks - 1 ? 3 : 0;
            const usize last = stack == 0 ? 3 : 6;
            for (usize i = first; i < last; ++i)
            {
                mesh.indices.push_back(static_cast<u16>(corners[kFaceIndices[i]]));
            }
        }
    }
    return mesh;
}

} // namespace kay::assets
