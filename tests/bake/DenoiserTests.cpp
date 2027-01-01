// SPDX-License-Identifier: MIT
// The denoiser of the lightmaps: what is left of a noise that is known, and that the light of a chart does
// not reach the one beside it. What it does to the light of the path tracer is in
// tests/bake/PathTracerTests.cpp.
#include <cmath>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "kay/bake/Denoiser.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::bake::Denoiser;
using kay::bake::LightmapImage;
using kay::bake::TexelState;
using kay::math::Vec3;

namespace
{

constexpr u32 kWidth = 128;
constexpr u32 kHeight = 64;

// Two charts beside each other, three texels apart: a dark one, and one a hundred times brighter.
struct Charts
{
    LightmapImage clean;
    LightmapImage noisy;

    Charts()
    {
        clean.width = kWidth;
        clean.height = kHeight;
        const usize count = usize{kWidth} * kHeight;
        clean.light.assign(count, Vec3(0.0f));
        clean.direction.assign(count, Vec3(0.0f));
        clean.states.assign(count, TexelState::Free);
        noisy = clean;
        u32 state = 1;
        const auto random = [&] // from 0 to 1
        {
            state = state * 747796405u + 2891336453u;
            return (static_cast<f32>(state >> 8u) + 0.5f) / 16777216.0f;
        };
        for (u32 y = 2; y < kHeight - 2; ++y)
        {
            for (u32 x = 2; x < kWidth - 2; ++x)
            {
                if (x >= 62 && x < 65)
                {
                    continue;
                }
                const usize i = usize{y} * kWidth + x;
                const f32 level = (x < 62 ? 0.5f : 50.0f) * (1.0f + static_cast<f32>(y) / kHeight);
                clean.states[i] = noisy.states[i] = TexelState::Lit;
                clean.light[i] = level * Vec3(1.0f, 0.8f, 0.6f);
                // As the average of a few paths: little for most of them, a lot for some, 1 on average.
                noisy.light[i] = clean.light[i] * -std::log(random());
                clean.direction[i] = Vec3(0.3f, 0.5f, -0.2f);
                noisy.direction[i] = clean.direction[i] + Vec3(random(), random(), random()) - Vec3(0.5f);
            }
        }
    }
};

// The average difference, as a part of the light, in the columns from `first` to `end`.
[[nodiscard]] f64 errorOf(const LightmapImage& image, const LightmapImage& clean, u32 first, u32 end)
{
    f64 sum = 0.0;
    usize count = 0;
    for (u32 y = 0; y < kHeight; ++y)
    {
        for (u32 x = first; x < end; ++x)
        {
            const usize i = usize{y} * kWidth + x;
            if (clean.states[i] == TexelState::Lit)
            {
                sum += f64{glm::length(image.light[i] - clean.light[i]) / glm::length(clean.light[i])};
                ++count;
            }
        }
    }
    return sum / static_cast<f64>(count);
}

} // namespace

TEST_CASE("bake::Denoiser: the noise goes away, and the light of a chart stays in it")
{
    const Charts charts;
    std::optional<Denoiser> denoiser = Denoiser::create();
    REQUIRE(denoiser.has_value());
    LightmapImage image = charts.noisy;
    REQUIRE(denoiser->denoise(image));
    for (const u32 first : {0u, 65u})
    {
        CAPTURE(first);
        const f64 before = errorOf(charts.noisy, charts.clean, first, first + 62);
        const f64 after = errorOf(image, charts.clean, first, first + 62);
        MESSAGE("error " << before << " -> " << after);
        CHECK(before > 0.5);
        CHECK(after < 0.1);
    }
    // At the edge of the dark chart, beside the bright one.
    const f64 atEdge = errorOf(image, charts.clean, 58, 62);
    MESSAGE("error at the edge " << atEdge);
    CHECK(atEdge < 0.15);

    f64 before = 0.0;
    f64 after = 0.0;
    for (usize i = 0; i < image.direction.size(); ++i)
    {
        if (charts.clean.states[i] == TexelState::Lit)
        {
            before += f64{glm::length(charts.noisy.direction[i] - charts.clean.direction[i])};
            after += f64{glm::length(image.direction[i] - charts.clean.direction[i])};
        }
    }
    MESSAGE("directions: " << after / before << " of the noise is left");
    CHECK(after < 0.25 * before);
}

TEST_CASE("bake::Denoiser: the texels without a surface have the light of those beside them")
{
    const Charts charts;
    std::optional<Denoiser> denoiser = Denoiser::create(2);
    REQUIRE(denoiser.has_value());
    LightmapImage image = charts.noisy;
    REQUIRE(denoiser->denoise(image));
    LightmapImage filled = image;
    kay::bake::fillLightmap(filled);
    CHECK((filled.light == image.light));
    CHECK((filled.direction == image.direction));
    CHECK(image.light[usize{30} * kWidth + 1].y > 0.1f);
}

TEST_CASE("bake::Denoiser: black and empty images stay as they are")
{
    std::optional<Denoiser> denoiser = Denoiser::create();
    REQUIRE(denoiser.has_value());
    LightmapImage empty;
    CHECK(denoiser->denoise(empty));

    LightmapImage black = Charts().clean;
    for (usize i = 0; i < black.light.size(); ++i)
    {
        black.light[i] = black.direction[i] = Vec3(0.0f);
    }
    REQUIRE(denoiser->denoise(black));
    for (const Vec3& light : black.light)
    {
        REQUIRE((light == Vec3(0.0f)));
    }
}
