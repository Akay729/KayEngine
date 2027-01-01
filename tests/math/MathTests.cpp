// SPDX-License-Identifier: MIT
// The projection and view matrices of kay::math, checked on points: what they do to depth, to the screen
// edges and to the memory layout decides what the shaders draw.
#include <array>
#include <cmath>
#include <cstring>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;

constexpr f32 kFov = kay::math::radians(60.0f);
constexpr f32 kAspect = 16.0f / 9.0f;
constexpr f32 kNear = 0.1f;

// Clip-space position of a point in view space.
[[nodiscard]] Vec4 project(const Vec3& point)
{
    return kay::math::perspectiveReverseZ(kFov, kAspect, kNear) * Vec4(point, 1.0f);
}

} // namespace

TEST_CASE("math::perspectiveReverseZ: depth 1 on the near plane and towards 0 far away")
{
    SUBCASE("near plane")
    {
        for (const Vec3& point : {Vec3(0.0f, 0.0f, -kNear), Vec3(0.05f, -0.03f, -kNear)})
        {
            const Vec4 clip = project(point);
            CHECK(clip.w == doctest::Approx(kNear));
            CHECK(clip.z / clip.w == doctest::Approx(1.0f));
        }
    }
    SUBCASE("far away")
    {
        const Vec4 clip = project(Vec3(0.0f, 0.0f, -1.0e6f));
        const f32 depth = clip.z / clip.w;
        CHECK(depth > 0.0f);
        CHECK(depth < 1.0e-6f);
        // Farther is smaller: the depth compare GreaterOrEqual keeps the nearest surface.
        const Vec4 nearer = project(Vec3(0.0f, 0.0f, -10.0f));
        CHECK(nearer.z / nearer.w > depth);
    }
    SUBCASE("behind the camera")
    {
        CHECK(project(Vec3(0.0f, 0.0f, 1.0f)).w < 0.0f);
    }
}

TEST_CASE("math::perspectiveReverseZ: the field of view reaches the screen edges")
{
    const f32 distance = 5.0f;
    const f32 halfHeight = distance * std::tan(kFov * 0.5f);
    // The top edge is at y = 1 in normalized device coordinates: Y goes up, the viewport flips it on screen.
    const Vec4 top = project(Vec3(0.0f, halfHeight, -distance));
    CHECK(top.y / top.w == doctest::Approx(1.0f));
    CHECK(top.x / top.w == doctest::Approx(0.0f));
    const Vec4 right = project(Vec3(halfHeight * kAspect, 0.0f, -distance));
    CHECK(right.x / right.w == doctest::Approx(1.0f));
}

TEST_CASE("math::lookAt: the observed point goes on the -Z axis and up stays up")
{
    const Vec3 eye(1.6f, 1.3f, 2.4f);
    const Vec3 target(0.0f, 0.0f, 0.0f);
    const Mat4 view = kay::math::lookAt(eye, target, Vec3(0.0f, 1.0f, 0.0f));

    const Vec4 observed = view * Vec4(target, 1.0f);
    CHECK(observed.x == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(observed.y == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(observed.z == doctest::Approx(-glm::length(target - eye)));
    CHECK(observed.w == doctest::Approx(1.0f));

    const Vec4 eyeInView = view * Vec4(eye, 1.0f);
    CHECK(glm::length(Vec3(eyeInView)) == doctest::Approx(0.0f).epsilon(1e-5));
    // A point above the eye ends up above the view axis.
    CHECK((view * Vec4(eye + Vec3(0.0f, 1.0f, 0.0f), 1.0f)).y > 0.0f);
}

TEST_CASE("math::Mat4: column-major in memory, like the shaders")
{
    // The translation is the fourth column, so it is at floats 12, 13 and 14: what mul(M, v) in a shader
    // expects from a matrix copied byte by byte into push constants.
    const Mat4 translation = glm::translate(Mat4(1.0f), Vec3(2.0f, 3.0f, 4.0f));
    std::array<f32, 16> floats{};
    std::memcpy(floats.data(), &translation, sizeof(floats));
    CHECK(floats[12] == 2.0f);
    CHECK(floats[13] == 3.0f);
    CHECK(floats[14] == 4.0f);
    CHECK(floats[15] == 1.0f);
    CHECK(floats[3] == 0.0f);
}

TEST_CASE("math::matrixFromColumns: the translation in the last four values, as in glTF")
{
    const Mat4 matrix = kay::math::matrixFromColumns(
        {0.0f, 0.0f, -2.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0.0f, 0.0f, 5.0f, 6.0f, 7.0f, 1.0f});
    CHECK((Vec3(matrix[3]) == Vec3(5.0f, 6.0f, 7.0f)));
    // The first column is where X goes: to -Z, and twice as long.
    CHECK((Vec3(matrix * Vec4(1.0f, 0.0f, 0.0f, 1.0f)) == Vec3(5.0f, 6.0f, 5.0f)));
    CHECK((Vec3(matrix * Vec4(0.0f, 0.0f, 1.0f, 0.0f)) == Vec3(4.0f, 0.0f, 0.0f)));
}

TEST_CASE("math::radians and math::degrees")
{
    CHECK(kay::math::radians(180.0f) == doctest::Approx(kay::math::kPi));
    CHECK(kay::math::degrees(kay::math::kPi * 0.5f) == doctest::Approx(90.0f));
    static_assert(kay::math::radians(0.0f) == 0.0f);
}

TEST_CASE("math::normalMatrix: normals stay perpendicular to the surface")
{
    using kay::math::Mat3;
    // A rotation carries normals like any other vector.
    const Mat4 rotation = glm::rotate(Mat4(1.0f), kay::math::radians(90.0f), Vec3(0.0f, 0.0f, 1.0f));
    const Vec3 rotated = kay::math::normalMatrix(rotation) * Vec3(1.0f, 0.0f, 0.0f);
    CHECK(rotated.x == doctest::Approx(0.0f));
    CHECK(rotated.y == doctest::Approx(1.0f));
    CHECK(rotated.z == doctest::Approx(0.0f));

    // A non-uniform scale: the surface x + y = 0, with tangent (1, -1, 0) and normal (1, 1, 0), stretched 2
    // times along x. The transformed normal must stay perpendicular to the transformed tangent.
    const Mat4 stretch = glm::scale(Mat4(1.0f), Vec3(2.0f, 1.0f, 1.0f));
    const Vec3 tangent = Vec3(stretch * Vec4(1.0f, -1.0f, 0.0f, 0.0f));
    const Vec3 normal = kay::math::normalMatrix(stretch) * Vec3(1.0f, 1.0f, 0.0f);
    CHECK(glm::dot(tangent, normal) == doctest::Approx(0.0f));
    // The plain 3x3 of the transform would not keep it perpendicular.
    CHECK(glm::dot(tangent, Mat3(stretch) * Vec3(1.0f, 1.0f, 0.0f)) != doctest::Approx(0.0f));

    // A flattening transform has no inverse: its own 3x3 comes back.
    const Mat4 flat = glm::scale(Mat4(1.0f), Vec3(1.0f, 0.0f, 1.0f));
    CHECK(kay::math::normalMatrix(flat) == Mat3(flat));
}

TEST_CASE("math::halfToFloat: normal, subnormal and special values")
{
    using kay::math::halfToFloat;
    CHECK(halfToFloat(0x0000) == 0.0f);
    CHECK(std::signbit(halfToFloat(0x8000)));
    CHECK(halfToFloat(0x3C00) == 1.0f);
    CHECK(halfToFloat(0xC000) == -2.0f);
    CHECK(halfToFloat(0x3555) == doctest::Approx(0.333251953125f).epsilon(1e-9));
    CHECK(halfToFloat(0x7BFF) == 65504.0f);              // the largest half
    CHECK(halfToFloat(0x0001) == std::ldexp(1.0f, -24)); // the smallest subnormal
    CHECK(halfToFloat(0x0400) == std::ldexp(1.0f, -14)); // the smallest normal
    CHECK(std::isinf(halfToFloat(0x7C00)));
    CHECK(halfToFloat(0xFC00) < 0.0f);
    CHECK(std::isnan(halfToFloat(0x7E00)));
}

TEST_CASE("math::floatToHalf: every half comes back, and what is between two goes to one of them")
{
    using kay::math::floatToHalf;
    using kay::math::halfToFloat;
    for (u32 half = 0; half < 0x7C00; ++half)
    {
        const auto value = static_cast<kay::u16>(half);
        if (floatToHalf(halfToFloat(value)) != value || floatToHalf(-halfToFloat(value)) != (value | 0x8000))
        {
            FAIL("the half " << half << " does not come back");
        }
    }
    CHECK(floatToHalf(1.0f + 0.4f / 1024.0f) == 0x3C00);
    CHECK(floatToHalf(1.0f + 0.6f / 1024.0f) == 0x3C01);
    CHECK(floatToHalf(1e6f) == 0x7C00); // too large: infinity
    CHECK(floatToHalf(1e-9f) == 0);
}

TEST_CASE("math::halton: the radical inverse of the index in the base")
{
    using kay::math::halton;
    // Base 2 halves the interval at each step, base 3 cuts it in thirds.
    const std::array<f32, 8> base2 = {1.0f / 2, 1.0f / 4, 3.0f / 4, 1.0f / 8,
                                      5.0f / 8, 3.0f / 8, 7.0f / 8, 1.0f / 16};
    const std::array<f32, 8> base3 = {1.0f / 3, 2.0f / 3, 1.0f / 9, 4.0f / 9,
                                      7.0f / 9, 2.0f / 9, 5.0f / 9, 8.0f / 9};
    for (u32 index = 1; index <= 8; ++index)
    {
        CAPTURE(index);
        CHECK(halton(index, 2) == doctest::Approx(base2[index - 1]).epsilon(1e-6));
        CHECK(halton(index, 3) == doctest::Approx(base3[index - 1]).epsilon(1e-6));
    }
    CHECK(halton(0, 2) == 0.0f);
    CHECK(halton(0, 3) == 0.0f);
    // Every value stays below 1, even for large indices.
    CHECK(halton(0xFFFFFFFFu, 2) < 1.0f);
    CHECK(halton(0xFFFFFFFFu, 3) < 1.0f);
}
