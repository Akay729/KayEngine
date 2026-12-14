// SPDX-License-Identifier: MIT
// The renderer's settings (kay::render::RenderSettings): plain data, tested without a GPU.
#include <limits>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderSettings.h"

namespace
{

using kay::f32;
using kay::platform::Extent2D;
using kay::render::FrameRateLimit;
using kay::render::RenderSettings;

} // namespace

TEST_CASE("render::RenderSettings: passes are declared on, turned off and on again")
{
    RenderSettings settings;
    // A pass never declared cannot be turned off.
    CHECK(settings.isPassEnabled("Cube"));

    settings.declarePass("Cube");
    settings.declarePass("Bloom");
    REQUIRE(settings.passes.size() == 2);
    CHECK(settings.passes[0].name == "Cube");
    CHECK(settings.passes[1].name == "Bloom");
    CHECK(settings.isPassEnabled("Cube"));

    settings.setPassEnabled("Cube", false);
    CHECK_FALSE(settings.isPassEnabled("Cube"));
    CHECK(settings.isPassEnabled("Bloom"));
    CHECK(settings.isPassEnabled("Other"));

    // Declaring a pass again keeps its place and its state.
    settings.declarePass("Cube");
    CHECK(settings.passes.size() == 2);
    CHECK(settings.passes[0].name == "Cube");
    CHECK_FALSE(settings.isPassEnabled("Cube"));

    settings.setPassEnabled("Cube", true);
    CHECK(settings.isPassEnabled("Cube"));
}

TEST_CASE("render::RenderSettings: sceneExtent scales each side, rounds, and keeps the scale in range")
{
    RenderSettings settings;
    CHECK(settings.resolutionScale == 1.0f);
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{1280, 720});

    settings.resolutionScale = 0.5f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{640, 360});
    // Rounded to the nearest pixel: 750.75 and 2.25.
    settings.resolutionScale = 0.75f;
    CHECK(settings.sceneExtent({1001, 3}) == Extent2D{751, 2});

    // The scale stays between kMinResolutionScale and 1.
    settings.resolutionScale = 0.1f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{320, 180});
    settings.resolutionScale = 2.0f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{1280, 720});
    settings.resolutionScale = std::numeric_limits<kay::f32>::quiet_NaN();
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{320, 180});

    // At least one pixel per side.
    settings.resolutionScale = RenderSettings::kMinResolutionScale;
    CHECK(settings.sceneExtent({1, 1}) == Extent2D{1, 1});
    CHECK(settings.sceneExtent({0, 0}) == Extent2D{1, 1});
}

TEST_CASE("render::RenderSettings: frameRateLimitFor follows the choice, the display and the range")
{
    RenderSettings settings;
    // Off by default: without vsync the frame rate shows what the machine can do.
    CHECK(settings.frameRateLimit == FrameRateLimit::Off);
    CHECK(settings.frameRateLimitFor(144.0f) == 0.0);

    settings.frameRateLimit = FrameRateLimit::Display;
    CHECK(settings.frameRateLimitFor(143.998f) == doctest::Approx(143.998).epsilon(1e-6));
    CHECK(settings.frameRateLimitFor(74.97f) == doctest::Approx(74.97).epsilon(1e-6));
    // An unknown rate gives no limit, whatever form it takes.
    CHECK(settings.frameRateLimitFor(0.0f) == 0.0);
    CHECK(settings.frameRateLimitFor(-60.0f) == 0.0);
    CHECK(settings.frameRateLimitFor(std::numeric_limits<f32>::quiet_NaN()) == 0.0);

    settings.frameRateLimit = FrameRateLimit::Custom;
    CHECK(settings.frameRateLimitFor(144.0f) == 60.0); // the default custom rate, whatever the display
    settings.customFrameRate = 72;
    CHECK(settings.frameRateLimitFor(0.0f) == 72.0);
    settings.customFrameRate = 5;
    CHECK(settings.frameRateLimitFor(144.0f) == static_cast<double>(RenderSettings::kMinFrameRate));
    settings.customFrameRate = 5000;
    CHECK(settings.frameRateLimitFor(144.0f) == static_cast<double>(RenderSettings::kMaxFrameRate));
}
