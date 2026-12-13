// SPDX-License-Identifier: MIT
// The renderer's settings (kay::render::RenderSettings): plain data, tested without a GPU.
#include <limits>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderSettings.h"

namespace
{

using kay::platform::Extent2D;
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
