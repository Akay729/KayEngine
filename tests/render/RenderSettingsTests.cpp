// SPDX-License-Identifier: MIT
// The renderer's settings (kay::render::RenderSettings): plain data, tested without a GPU.
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderSettings.h"

namespace
{

using kay::f32;
using kay::usize;
using kay::platform::Extent2D;
using kay::render::FrameRateLimit;
using kay::render::RenderSettings;

// True when `text` names `view`. Comparing views in CHECK itself does not compile: doctest prints the values
// with the toString it finds next to the enum, which returns a std::string_view it cannot print.
[[nodiscard]] bool namesView(std::string_view text, kay::render::GBufferView view)
{
    const std::optional<kay::render::GBufferView> parsed = kay::render::gbufferViewFromString(text);
    return parsed.has_value() && *parsed == view;
}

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

    // Above 1 the image is larger than the output.
    settings.resolutionScale = 1.5f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{1920, 1080});

    // The scale stays between kMinResolutionScale and kMaxResolutionScale.
    settings.resolutionScale = 0.1f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{320, 180});
    settings.resolutionScale = 3.0f;
    CHECK(settings.sceneExtent({1280, 720}) == Extent2D{2560, 1440});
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
    CHECK((settings.frameRateLimit == FrameRateLimit::Off));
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

TEST_CASE("render::FrameRateLimit: every limit once, each with its name")
{
    REQUIRE(kay::render::kFrameRateLimits.size() == 3u);
    CHECK((toString(kay::render::kFrameRateLimits[0]) == "Off"));
    CHECK((toString(kay::render::kFrameRateLimits[1]) == "Display"));
    CHECK((toString(kay::render::kFrameRateLimits[2]) == "Custom"));
}

TEST_CASE("render::AntiAliasing: every technique once, by its name in any case")
{
    using kay::render::AntiAliasing;
    const auto names = [](std::string_view text, AntiAliasing antiAliasing)
    {
        const std::optional<AntiAliasing> parsed = kay::render::antiAliasingFromString(text);
        return parsed.has_value() && *parsed == antiAliasing;
    };
    for (const AntiAliasing antiAliasing : kay::render::kAntiAliasings)
    {
        CHECK(names(kay::render::toString(antiAliasing), antiAliasing));
    }
    CHECK(kay::render::kAntiAliasings.size() == 7);
    CHECK(names("taa", AntiAliasing::Taa));
    CHECK(names("MSAA", AntiAliasing::Msaa));
    CHECK(names("fxaa", AntiAliasing::Fxaa));
    CHECK(names("smaa", AntiAliasing::Smaa));
    CHECK(names("fsr3", AntiAliasing::Fsr3));
    CHECK(names("sgsr2", AntiAliasing::Sgsr2));
    CHECK(names("none", AntiAliasing::None));
    // The samples are the sandbox's option, not part of the name.
    CHECK_FALSE(kay::render::antiAliasingFromString("msaa4").has_value());
    CHECK((RenderSettings{}.antiAliasing == AntiAliasing::Taa));
    CHECK(RenderSettings{}.msaa.samples == kay::render::MsaaSettings::kDefaultSamples);
    CHECK_FALSE(RenderSettings{}.msaa.everySample);
}

TEST_CASE("render::GBufferView: every view once, by its name in any case")
{
    using kay::render::GBufferView;
    using kay::render::gbufferViewFromString;
    for (usize index = 0; index < kay::render::kGBufferViews.size(); ++index)
    {
        const GBufferView view = kay::render::kGBufferViews[index];
        const std::string name(kay::render::toString(view));
        CAPTURE(name);
        CHECK(static_cast<usize>(view) == index); // in the order of the enum, which the shader numbers
        CHECK(namesView(kay::render::toString(view), view));
    }
    CHECK(kay::render::kGBufferViews.size() == 14);
    CHECK(namesView("msaa-edges", GBufferView::MsaaEdges));
    CHECK(namesView("light-count", GBufferView::LightCount));
    CHECK(namesView("lightmap-uv", GBufferView::LightmapUv));
    CHECK(namesView("lightmap", GBufferView::Lightmap));
    CHECK(std::string(kay::render::toString(GBufferView::Final)) == "Final");
    // The two occlusions: the one of the materials' maps and the one computed every frame. On a command line
    // a hyphen takes the place of the space.
    CHECK(std::string(kay::render::toString(GBufferView::MapOcclusion)) == "Map occlusion");
    CHECK(std::string(kay::render::toString(GBufferView::AmbientOcclusion)) == "Ambient occlusion");
    CHECK(namesView("map-occlusion", GBufferView::MapOcclusion));
    CHECK(namesView("Ambient-Occlusion", GBufferView::AmbientOcclusion));
    CHECK_FALSE(gbufferViewFromString("occlusion").has_value());
    CHECK_FALSE(gbufferViewFromString("mapocclusion").has_value());
    CHECK(namesView("normal", GBufferView::Normal));
    CHECK(namesView("DEPTH", GBufferView::Depth));
    CHECK(std::string(kay::render::toString(GBufferView::ShadowMap)) == "Shadow map");
    CHECK(namesView("shadow-map", GBufferView::ShadowMap));
    CHECK(std::string(kay::render::toString(GBufferView::Velocity)) == "Velocity");
    CHECK(namesView("velocity", GBufferView::Velocity));
    CHECK_FALSE(gbufferViewFromString("").has_value());
    CHECK_FALSE(gbufferViewFromString("norm").has_value());
    CHECK_FALSE(gbufferViewFromString("normals").has_value());
    // The frame shows its image until the panel or --view chooses otherwise.
    CHECK(std::string(kay::render::toString(RenderSettings{}.gbufferView)) == "Final");
}

TEST_CASE("render::AmbientOcclusionQuality: every quality once, by its name in any case")
{
    using kay::render::AmbientOcclusionQuality;
    using kay::render::ambientOcclusionQualityFromString;
    for (usize index = 0; index < kay::render::kAmbientOcclusionQualities.size(); ++index)
    {
        const AmbientOcclusionQuality quality = kay::render::kAmbientOcclusionQualities[index];
        const std::string name(kay::render::toString(quality));
        CAPTURE(name);
        CHECK(static_cast<usize>(quality) == index);
        const std::optional<AmbientOcclusionQuality> parsed = ambientOcclusionQualityFromString(name);
        REQUIRE(parsed.has_value());
        CHECK((*parsed == quality));
    }
    CHECK(kay::render::kAmbientOcclusionQualities.size() == 4);
    CHECK((ambientOcclusionQualityFromString("ultra") == AmbientOcclusionQuality::Ultra));
    CHECK_FALSE(ambientOcclusionQualityFromString("").has_value());
    CHECK_FALSE(ambientOcclusionQualityFromString("medium-half").has_value());
    CHECK((RenderSettings{}.ambientOcclusion.quality == AmbientOcclusionQuality::High));
    CHECK(RenderSettings{}.ambientOcclusion.halfResolution);
}

TEST_CASE("render::Tonemapper: every curve once, by its name in any case")
{
    using kay::render::Tonemapper;
    using kay::render::tonemapperFromString;
    for (usize index = 0; index < kay::render::kTonemappers.size(); ++index)
    {
        const Tonemapper tonemapper = kay::render::kTonemappers[index];
        const std::string name(kay::render::toString(tonemapper));
        CAPTURE(name);
        CHECK(static_cast<usize>(tonemapper) == index);
        const std::optional<Tonemapper> parsed = tonemapperFromString(name);
        REQUIRE(parsed.has_value());
        CHECK((*parsed == tonemapper));
    }
    CHECK(kay::render::kTonemappers.size() == 3);
    CHECK((tonemapperFromString("pbr-neutral") == Tonemapper::PbrNeutral));
    CHECK((tonemapperFromString("aces") == Tonemapper::Aces));
    CHECK_FALSE(tonemapperFromString("").has_value());
    CHECK_FALSE(tonemapperFromString("neutral").has_value());
    CHECK((RenderSettings{}.tonemapper == Tonemapper::PbrNeutral));
}

TEST_CASE("render::ExposureSettings: the modes have names and the defaults lie within the ranges")
{
    using kay::render::ExposureMode;
    using kay::render::ExposureSettings;
    std::string names;
    for (usize index = 0; index < kay::render::kExposureModes.size(); ++index)
    {
        CHECK(static_cast<usize>(kay::render::kExposureModes[index]) == index);
        names += kay::render::toString(kay::render::kExposureModes[index]);
        names += ' ';
    }
    CHECK(names == "Automatic Camera Manual ");

    const ExposureSettings settings;
    CHECK((settings.mode == ExposureMode::Automatic));
    CHECK(settings.minEv100 >= ExposureSettings::kMinEv100);
    CHECK(settings.minEv100 < settings.ev100);
    CHECK(settings.ev100 < settings.maxEv100);
    CHECK(settings.maxEv100 <= ExposureSettings::kMaxEv100);
    CHECK(settings.lowPercentile < settings.highPercentile);
    CHECK(settings.speedToDark < settings.speedToLight);
}
