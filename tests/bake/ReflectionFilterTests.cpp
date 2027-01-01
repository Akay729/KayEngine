// SPDX-License-Identifier: MIT
// kay::bake::ReflectionFilter: what surfaces of each roughness reflect of a picture.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/ReflectionProbes.h"
#include "kay/bake/ReflectionFilter.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"
#include "kay/rhi/Device.h"

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::bake::ReflectionFilter;
using kay::math::Vec3;

namespace
{

constexpr u32 kSide = 128;

[[nodiscard]] Vec3 directionOf(usize texel, u32 side)
{
    const usize inFace = texel % (usize{side} * side);
    return kay::math::cubeDirection(static_cast<u32>(texel / (usize{side} * side)),
                                    (static_cast<f32>(inFace % side) + 0.5f) / static_cast<f32>(side),
                                    (static_cast<f32>(inFace / side) + 0.5f) / static_cast<f32>(side));
}

[[nodiscard]] std::vector<Vec3> pictureOf(const std::function<Vec3(const Vec3&)>& color)
{
    std::vector<Vec3> pixels;
    for (usize i = 0; i < usize{kSide} * kSide * kay::math::kCubeFaceCount; ++i)
    {
        pixels.push_back(color(directionOf(i, kSide)));
    }
    return pixels;
}

// The mean of cos(l) over the lobe of the GGX looked at from the front, weighted as the filter does: what is
// left of a picture that grows along a direction.
[[nodiscard]] f64 slopeLeft(f64 roughness)
{
    constexpr u32 kSteps = 20000;
    const f64 a2 = std::pow(roughness, 4.0);
    f64 sum = 0.0;
    f64 weights = 0.0;
    for (u32 i = 0; i < kSteps; ++i)
    {
        // Half angles from 0 to 45 degrees, beyond which the light is under the surface.
        const f64 half = static_cast<f64>(kay::math::kPi) / 4.0 * (i + 0.5) / kSteps;
        const f64 cosine = std::cos(half);
        const f64 d = (a2 - 1.0) * cosine * cosine + 1.0;
        const f64 nDotL = std::cos(2.0 * half);
        const f64 weight = a2 / (d * d) * cosine * std::sin(half) * nDotL;
        sum += weight * nDotL;
        weights += weight;
    }
    return sum / weights;
}

} // namespace

TEST_CASE("bake::meanLuminance: over the directions, not over the texels")
{
    CHECK(kay::bake::meanLuminance(pictureOf([](const Vec3&) { return Vec3(3.0f); }), kSide) ==
          doctest::Approx(3.0));
    // The square of a coordinate is a third on the sphere, and more over the texels, which are denser at the
    // corners.
    const auto picture = pictureOf([](const Vec3& direction) { return Vec3(direction.y * direction.y); });
    CHECK(kay::bake::meanLuminance(picture, kSide) == doctest::Approx(1.0 / 3.0).epsilon(1e-3));
}

TEST_CASE("bake::ReflectionFilter: an even picture stays, and one that grows along a direction flattens")
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
    REQUIRE(device.has_value());
    const auto shader = kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "reflection_filter.spv");
    REQUIRE(shader.has_value());
    std::optional<ReflectionFilter> filter = ReflectionFilter::create(*device, *shader);
    REQUIRE(filter.has_value());

    // Red is even; green grows along a direction that is in the middle of no face, blue along the opposite
    // one.
    const Vec3 along = glm::normalize(Vec3(0.3f, 0.8f, -0.5f));
    const auto picture = pictureOf(
        [&along](const Vec3& direction)
        {
            const f32 slope = glm::dot(direction, along);
            return Vec3(5.0f, 2.0f + slope, 2.0f - slope);
        });
    const auto levels = filter->levels(picture, kSide);
    REQUIRE(levels.has_value());
    const u32 count = kay::assets::reflectionLevelCount(kSide);
    REQUIRE(levels->size() == count);
    CHECK((levels->front() == picture)); // a mirror
    for (u32 level = 1; level < count; ++level)
    {
        CAPTURE(level);
        const u32 side = kSide >> level;
        const std::vector<Vec3>& texels = (*levels)[level];
        REQUIRE(texels.size() == usize{side} * side * kay::math::kCubeFaceCount);
        const auto left = static_cast<f32>(slopeLeft(static_cast<f64>(level) / static_cast<f64>(count - 1)));
        CAPTURE(left);
        f32 worst = 0.0f;
        f32 worstEven = 0.0f;
        for (usize i = 0; i < texels.size(); ++i)
        {
            const f32 slope = left * glm::dot(directionOf(i, side), along);
            worst =
                std::max({worst, std::abs(texels[i].y - 2.0f - slope), std::abs(texels[i].z - 2.0f + slope)});
            worstEven = std::max(worstEven, std::abs(texels[i].x - 5.0f));
        }
        CHECK(worst < 0.02f);
        CHECK(worstEven < 1e-3f);
    }
    CHECK(device->validationMessageCount() == 0);
}
