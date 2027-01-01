// SPDX-License-Identifier: MIT
// kay::math::SphericalHarmonics against functions whose harmonics, or whose illuminance, are known.
#include <algorithm>
#include <cmath>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::math::addLight;
using kay::math::illuminanceFrom;
using kay::math::kPi;
using kay::math::SphericalHarmonics;
using kay::math::valueAt;
using kay::math::Vec3;

constexpr u32 kDirections = 20000;

// Spread evenly over the sphere: the points of a spiral.
[[nodiscard]] Vec3 directionOf(u32 index)
{
    const f64 z = 1.0 - (2.0 * index + 1.0) / kDirections;
    const f64 angle = index * 2.399963229728653; // the golden angle
    const f64 radius = std::sqrt(1.0 - z * z);
    return {static_cast<f32>(radius * std::cos(angle)), static_cast<f32>(z),
            static_cast<f32>(radius * std::sin(angle))};
}

// The harmonics of a luminance that depends on the direction.
template <typename Function>
[[nodiscard]] SphericalHarmonics project(const Function& luminance)
{
    SphericalHarmonics light;
    for (u32 i = 0; i < kDirections; ++i)
    {
        const Vec3 direction = directionOf(i);
        addLight(light, direction, luminance(direction) * (4.0f * kPi / static_cast<f32>(kDirections)));
    }
    return light;
}

// The illuminance of a surface that looks toward `normal`, by adding up all the directions.
template <typename Function>
[[nodiscard]] f64 integrate(const Function& luminance, const Vec3& normal)
{
    f64 sum = 0.0;
    for (u32 i = 0; i < kDirections; ++i)
    {
        const Vec3 direction = directionOf(i);
        sum += f64{luminance(direction).x} * std::max(f64{glm::dot(direction, normal)}, 0.0);
    }
    return sum * 4.0 * f64{kPi} / kDirections;
}

} // namespace

TEST_CASE("math::SphericalHarmonics: the harmonics of functions that are known")
{
    // A constant has only the first one.
    const SphericalHarmonics constant = project([](const Vec3&) { return Vec3(1.0f, 2.0f, 0.5f); });
    CHECK(constant.coefficients[0].x == doctest::Approx(std::sqrt(4.0f * kPi)).epsilon(1e-3));
    CHECK(constant.coefficients[0].y == doctest::Approx(2.0f * std::sqrt(4.0f * kPi)).epsilon(1e-3));
    for (usize i = 1; i < kay::math::kHarmonicCount; ++i)
    {
        CAPTURE(i);
        CHECK(std::abs(constant.coefficients[i].y) < 1e-3f);
    }
    // The cosine around z, on one side: 1, the square root of 1/3 and that of 5/64 times that of pi, where
    // the functions are around z too, and 0 elsewhere.
    const SphericalHarmonics cosine =
        project([](const Vec3& direction) { return Vec3(std::max(direction.z, 0.0f)); });
    for (usize i = 0; i < kay::math::kHarmonicCount; ++i)
    {
        CAPTURE(i);
        const f32 expected = i == 0   ? std::sqrt(kPi) / 2.0f
                             : i == 2 ? std::sqrt(kPi / 3.0f)
                             : i == 6 ? std::sqrt(5.0f * kPi) / 8.0f
                                      : 0.0f;
        CHECK(std::abs(cosine.coefficients[i].x - expected) < 2e-3f);
    }
    // Each function, projected, is itself: they are of length 1 and have nothing in common.
    for (usize which = 0; which < kay::math::kHarmonicCount; ++which)
    {
        const SphericalHarmonics one = project([which](const Vec3& direction)
                                               { return Vec3(kay::math::harmonicsAt(direction)[which]); });
        for (usize i = 0; i < kay::math::kHarmonicCount; ++i)
        {
            CAPTURE(which);
            CAPTURE(i);
            CHECK(std::abs(one.coefficients[i].x - (i == which ? 1.0f : 0.0f)) < 2e-3f);
        }
    }
}

TEST_CASE("math::illuminanceFrom: a uniform sky gives pi times its luminance to every side")
{
    const SphericalHarmonics illuminance =
        illuminanceFrom(project([](const Vec3&) { return Vec3(100.0f, 50.0f, 0.0f); }));
    for (u32 i = 0; i < kDirections; i += 997)
    {
        const Vec3 value = valueAt(illuminance, directionOf(i));
        CHECK(value.x == doctest::Approx(100.0f * kPi).epsilon(1e-3));
        CHECK(value.y == doctest::Approx(50.0f * kPi).epsilon(1e-3));
        CHECK(std::abs(value.z) < 1e-3f);
    }
}

TEST_CASE("math::illuminanceFrom: the light of a sky that changes is that of the whole integral, nearly")
{
    struct Sky
    {
        const char* name = "";
        Vec3 (*luminance)(const Vec3& direction) = nullptr;
        f64 tolerance = 0.0; // next to the brightest side
    };
    const Sky skies[] = {
        {"from top to bottom", [](const Vec3& direction) { return Vec3(0.5f + 0.5f * direction.y); }, 0.001},
        {"black below", [](const Vec3& direction) { return Vec3(direction.y > 0.0f ? 1.0f : 0.0f); }, 0.03},
        {"a window", [](const Vec3& direction)
         { return Vec3(direction.x > 0.5f && std::abs(direction.y) < 0.5f ? 1.0f : 0.0f); }, 0.08},
    };
    for (const Sky& sky : skies)
    {
        CAPTURE(sky.name);
        const SphericalHarmonics illuminance = illuminanceFrom(project(sky.luminance));
        f64 brightest = 0.0;
        f64 worst = 0.0;
        for (u32 i = 0; i < kDirections; i += 397)
        {
            const Vec3 normal = directionOf(i);
            const f64 expected = integrate(sky.luminance, normal);
            brightest = std::max(brightest, expected);
            worst = std::max(worst, std::abs(f64{valueAt(illuminance, normal).x} - expected));
        }
        CAPTURE(worst / brightest);
        CHECK(worst < sky.tolerance * brightest);
    }
}

TEST_CASE("math::SphericalHarmonics: they add up and scale as the light they stand for")
{
    SphericalHarmonics first;
    addLight(first, Vec3(0.0f, 1.0f, 0.0f), Vec3(3.0f));
    SphericalHarmonics second;
    addLight(second, Vec3(1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 2.0f));
    const Vec3 toward = glm::normalize(Vec3(1.0f, 2.0f, -0.5f));
    const Vec3 expected = valueAt(first, toward) * 0.5f + valueAt(second, toward);
    first *= 0.5f;
    first += second;
    const Vec3 mixed = valueAt(first, toward);
    for (int c = 0; c < 3; ++c)
    {
        CHECK(mixed[c] == doctest::Approx(expected[c]));
    }
    // A lamp: the side that looks at it gets a little more than it gives, the opposite one nearly nothing.
    SphericalHarmonics lamp;
    addLight(lamp, toward, Vec3(1.0f));
    lamp = illuminanceFrom(lamp);
    CHECK(valueAt(lamp, toward).x == doctest::Approx(1.0625f).epsilon(1e-3));
    CHECK(valueAt(lamp, -toward).x == doctest::Approx(0.0625f).epsilon(1e-3));
}
