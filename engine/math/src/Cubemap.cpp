// SPDX-License-Identifier: MIT
#include "kay/math/Cubemap.h"

#include <array>
#include <cmath>

#include "kay/core/Assert.h"

namespace kay::math
{

CubeFace cubeFace(u32 face)
{
    KAY_ASSERT_MSG(face < kCubeFaceCount, "A cubemap has no face {}", face);
    static constexpr std::array<CubeFace, kCubeFaceCount> kFaces = {{
        {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, -1.0f, 0.0f}},
        {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, -1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
        {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
        {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        {{0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
    }};
    return kFaces[face];
}

Vec3 cubeDirection(u32 face, f32 u, f32 v)
{
    const CubeFace axes = cubeFace(face);
    return glm::normalize(axes.forward + axes.right * (2.0f * u - 1.0f) + axes.down * (2.0f * v - 1.0f));
}

f32 cubeTexelSolidAngle(u32 x, u32 y, u32 side)
{
    // The solid angle of the rectangle from the center of the face to a corner, whose sides are `a` and `b`
    // when the face is one unit away.
    const auto corner = [](f32 a, f32 b)
    {
        return std::atan2(a * b, std::sqrt(a * a + b * b + 1.0f));
    };
    const f32 texel = 2.0f / static_cast<f32>(side);
    const f32 left = static_cast<f32>(x) * texel - 1.0f;
    const f32 top = static_cast<f32>(y) * texel - 1.0f;
    const f32 right = left + texel;
    const f32 bottom = top + texel;
    return corner(left, top) - corner(left, bottom) - corner(right, top) + corner(right, bottom);
}

} // namespace kay::math
