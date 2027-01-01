// SPDX-License-Identifier: MIT
// kay::math::cubeDirection: the faces of a cubemap meet, and fill the sphere. That they are where the GPU
// looks for them is up to tests/rhi/CubeTextureTests.cpp.
#include <array>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::f64;
using kay::u32;
using kay::math::cubeDirection;
using kay::math::CubeFace;
using kay::math::cubeFace;
using kay::math::kCubeFaceCount;
using kay::math::Vec3;

TEST_CASE("math::cubeFace: six ways to look, with their images turned as Vulkan wants")
{
    constexpr std::array<Vec3, kCubeFaceCount> kForward = {Vec3(1.0f, 0.0f, 0.0f), Vec3(-1.0f, 0.0f, 0.0f),
                                                           Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f),
                                                           Vec3(0.0f, 0.0f, 1.0f), Vec3(0.0f, 0.0f, -1.0f)};
    for (u32 face = 0; face < kCubeFaceCount; ++face)
    {
        CAPTURE(face);
        const CubeFace axes = cubeFace(face);
        CHECK((axes.forward == kForward[face]));
        CHECK((glm::cross(axes.down, axes.right) == axes.forward));
        CHECK(glm::distance(cubeDirection(face, 0.5f, 0.5f), axes.forward) < 1e-6f);
        // A corner of the image is a corner of the cube.
        const Vec3 corner = cubeDirection(face, 1.0f, 0.0f);
        CHECK(glm::distance(corner, glm::normalize(axes.forward + axes.right - axes.down)) < 1e-6f);
    }
    // The right side of +Z is the left side of +X.
    CHECK(glm::distance(cubeDirection(4, 1.0f, 0.3f), cubeDirection(0, 0.0f, 0.3f)) < 1e-6f);
}

TEST_CASE("math::cubeTexelSolidAngle: the texels of the six faces fill the sphere, the middle ones the most")
{
    for (const u32 side : {1u, 2u, 7u, 64u})
    {
        CAPTURE(side);
        f64 sum = 0.0;
        for (u32 y = 0; y < side; ++y)
        {
            for (u32 x = 0; x < side; ++x)
            {
                sum += static_cast<f64>(kay::math::cubeTexelSolidAngle(x, y, side));
            }
        }
        CHECK(sum * kCubeFaceCount == doctest::Approx(4.0 * static_cast<f64>(kay::math::kPi)).epsilon(1e-4));
    }
    CHECK(kay::math::cubeTexelSolidAngle(32, 32, 64) > 4.0f * kay::math::cubeTexelSolidAngle(0, 0, 64));
}
