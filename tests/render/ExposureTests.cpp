// SPDX-License-Identifier: MIT
// The automatic exposure (render::ExposurePass) on the GPU. The tests make the images it measures, in half
// floats as hdr, so that the average luminance is known, and read what the pass did from its copy for the
// CPU: the exposure value it asks for, the adaptation over time, the pixels left out, the limits. Then, with
// the pass "Tonemap" behind it in the same graph, the exposure that reaches the final image.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <glm/gtc/packing.hpp>

#include "TonemapReference.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/ExposurePass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/TexturePool.h"
#include "kay/render/TonemapPass.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::math::Vec3;
using kay::platform::Extent2D;
using kay::render::ExposurePass;
using kay::render::ExposureReading;
using kay::render::ExposureSettings;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::render::TonemapPass;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

// Not multiples of the 32 pixels that a group of the histogram covers: the groups on the edges count in part.
constexpr Extent2D kImageSize{70, 45};
// The pass counts the pixels with even coordinates, one in four: a grid of 35 x 23.
constexpr Extent2D kCounted{(kImageSize.width + 1) / 2, (kImageSize.height + 1) / 2};
constexpr u32 kPixelCount = kCounted.width * kCounted.height;
// Half the width of a bin of the histogram, 0.1 EV, and the rounding of the half floats: how far the measure
// of a uniform image can be from its luminance.
constexpr f32 kBinError = 0.052f;

[[nodiscard]] std::vector<std::byte> readShader(const char* name)
{
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / name);
    REQUIRE(shader.has_value());
    return *shader;
}

// The color of pixel (x, y) of an image.
using ImageColor = std::function<Vec3(u32, u32)>;

// The device and the pass, destroyed in the reverse order, with the settings of the tests: the widest limits.
struct ExposureFixture
{
    std::optional<Device> device;
    std::optional<ExposurePass> pass;
    ExposureSettings settings;

    ExposureFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = Device::create(desc);
        REQUIRE(device.has_value());
        const std::vector<std::byte> shader = readShader("exposure.spv");
        kay::render::ExposurePassDesc passDesc;
        passDesc.shader = shader;
        pass = ExposurePass::create(*device, passDesc);
        REQUIRE(pass.has_value());
        settings.minEv100 = ExposureSettings::kMinEv100;
        settings.maxEv100 = ExposureSettings::kMaxEv100;
    }

    // An image of kImageSize pixels in half floats.
    [[nodiscard]] TextureHandle image(const ImageColor& color)
    {
        kay::rhi::TextureDesc desc;
        desc.width = kImageSize.width;
        desc.height = kImageSize.height;
        desc.format = Format::Rgba16Float;
        desc.usage = TextureUsage::Sampled;
        desc.debugName = "test: hdr";
        const TextureHandle texture = device->createTexture(desc);
        REQUIRE(texture.isValid());
        std::vector<u16> halves;
        halves.reserve(usize{kImageSize.width} * kImageSize.height * 4);
        for (u32 y = 0; y < kImageSize.height; ++y)
        {
            for (u32 x = 0; x < kImageSize.width; ++x)
            {
                const Vec3 value = color(x, y);
                for (const f32 channel : {value.r, value.g, value.b, 1.0f})
                {
                    halves.push_back(glm::packHalf1x16(channel));
                }
            }
        }
        REQUIRE(device->uploadTexture(texture, 0, std::as_bytes(std::span(halves))));
        return texture;
    }
    [[nodiscard]] TextureHandle uniformImage(f32 luminance)
    {
        return image([luminance](u32, u32) { return Vec3(luminance); });
    }

    // One frame: the pass on `texture`, `seconds` after the one before.
    void run(TextureHandle texture, f32 seconds)
    {
        TexturePool pool(*device);
        RenderGraph graph;
        const GraphTexture hdr = graph.importTexture(texture, TextureState::ShaderRead, "test: hdr");
        static_cast<void>(pass->addPass(graph, hdr, kImageSize, settings, seconds));
        CHECK(std::string(graph.passName(0)) == "Exposure");
        bool executed = false;
        REQUIRE(device->submitImmediate([&](CommandList& commands)
                                        { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
    }

    // The same, and what the pass did: its copy for the CPU arrives kFramesInFlight frames later, and time
    // stands still in those.
    [[nodiscard]] ExposureReading measure(TextureHandle texture, f32 seconds)
    {
        run(texture, seconds);
        for (u32 frame = 0; frame < kay::rhi::kFramesInFlight; ++frame)
        {
            run(texture, 0.0f);
        }
        const std::optional<ExposureReading> reading = pass->reading();
        REQUIRE(reading.has_value());
        return *reading;
    }
};

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

void checkNear(f32 actual, f32 expected, f32 tolerance)
{
    CAPTURE(actual);
    CAPTURE(expected);
    CHECK(std::abs(actual - expected) <= tolerance);
}

} // namespace

TEST_CASE("render::exposureFromEv100: the factor of a camera, and the middle gray of the average")
{
    // At EV 0 the brightest luminance is 1.2 cd/m²; one EV more halves the image.
    CHECK(kay::render::exposureFromEv100(0.0f) == doctest::Approx(1.0f / 1.2f));
    CHECK(kay::render::exposureFromEv100(6.0f) == doctest::Approx(1.0f / 76.8f));
    CHECK(kay::render::exposureFromEv100(7.0f) == doctest::Approx(0.5f / 76.8f));
    // The luminance that EV 0 makes 18% of white; twelve doublings more are 12 EV more.
    CHECK(kay::render::ev100FromLuminance(0.216f) == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(kay::render::ev100FromLuminance(0.216f * 4096.0f) == doctest::Approx(12.0f));
    // Whatever the luminance, an image of that average becomes the same gray.
    for (const f32 luminance : {0.01f, 1.0f, 500.0f})
    {
        CHECK(luminance * kay::render::exposureFromEv100(kay::render::ev100FromLuminance(luminance)) ==
              doctest::Approx(0.18f));
    }
}

TEST_CASE("render::ExposurePass: a uniform image exposes for its luminance at once")
{
    ExposureFixture fixture;
    // The first frame does not adapt: it starts from what the image asks for, whatever the time.
    for (const f32 luminance : {0.002f, 0.3f, 1.0f, 25.0f, 4000.0f, 20000.0f})
    {
        CAPTURE(luminance);
        fixture.pass->reset();
        const TextureHandle image = fixture.uniformImage(luminance);
        const ExposureReading reading = fixture.measure(image, 0.016f);
        checkNear(reading.meteredEv100, kay::render::ev100FromLuminance(luminance), kBinError);
        CHECK(reading.ev100 == reading.meteredEv100);
        // Every pixel of the grid once, those of the groups cut by the edges included.
        CHECK(reading.pixelCount == kPixelCount);
        fixture.device->destroyTexture(image);
    }
    // The luminance weighs the channels as the eye does: green counts ten times as much as blue.
    const std::array<Vec3, 3> colors = {Vec3(10.0f, 0.0f, 0.0f), Vec3(0.0f, 10.0f, 0.0f),
                                        Vec3(0.0f, 0.0f, 10.0f)};
    constexpr std::array<f32, 3> kWeights = {0.2126f, 0.7152f, 0.0722f};
    for (usize i = 0; i < colors.size(); ++i)
    {
        CAPTURE(i);
        fixture.pass->reset();
        const TextureHandle image = fixture.image([&colors, i](u32, u32) { return colors[i]; });
        checkNear(fixture.measure(image, 0.016f).meteredEv100,
                  kay::render::ev100FromLuminance(10.0f * kWeights[i]), kBinError);
        fixture.device->destroyTexture(image);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::ExposurePass: the copy for the CPU arrives kFramesInFlight frames later")
{
    ExposureFixture fixture;
    const TextureHandle dark = fixture.uniformImage(1.0f);
    const TextureHandle bright = fixture.uniformImage(100.0f);
    CHECK_FALSE(fixture.pass->reading().has_value());
    fixture.run(dark, 0.0f);
    for (u32 frame = 1; frame < kay::rhi::kFramesInFlight; ++frame)
    {
        fixture.run(bright, 0.0f);
        CHECK_FALSE(fixture.pass->reading().has_value());
    }
    fixture.run(bright, 0.0f);
    REQUIRE(fixture.pass->reading().has_value());
    // That of the first frame, the dark one.
    checkNear(fixture.pass->reading()->meteredEv100, kay::render::ev100FromLuminance(1.0f), kBinError);
    fixture.run(bright, 0.0f);
    checkNear(fixture.pass->reading()->meteredEv100, kay::render::ev100FromLuminance(100.0f), kBinError);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::ExposurePass: the exposure follows the image at the speeds of the settings")
{
    ExposureFixture fixture;
    fixture.settings.speedToLight = 3.0f;
    fixture.settings.speedToDark = 0.5f;
    const TextureHandle dark = fixture.uniformImage(1.0f);
    const TextureHandle bright = fixture.uniformImage(256.0f); // 8 EV more
    const f32 darkEv = fixture.measure(dark, 0.0f).ev100;

    // Toward the light, a fifth of a second: it covers 1 - exp(-0.6) of the way.
    const ExposureReading first = fixture.measure(bright, 0.2f);
    const f32 brightEv = first.meteredEv100;
    checkNear(brightEv - darkEv, 8.0f, 2.0f * kBinError);
    checkNear(first.ev100, brightEv + (darkEv - brightEv) * std::exp(-0.6f), 1e-3f);
    // The same fifth in ten steps of a fiftieth: the frame rate does not change the adaptation.
    for (u32 frame = 0; frame < 9; ++frame)
    {
        fixture.run(bright, 0.02f);
    }
    const ExposureReading second = fixture.measure(bright, 0.02f);
    checkNear(second.ev100, brightEv + (darkEv - brightEv) * std::exp(-1.2f), 1e-3f);
    // Two seconds later it has arrived.
    checkNear(fixture.measure(bright, 2.0f).ev100, brightEv, 0.01f);

    // Back to the dark it is slower: one second covers 1 - exp(-0.5) of the way.
    const f32 start = fixture.measure(bright, 10.0f).ev100;
    const ExposureReading back = fixture.measure(dark, 1.0f);
    checkNear(back.meteredEv100, darkEv, 1e-3f);
    checkNear(back.ev100, darkEv + (start - darkEv) * std::exp(-0.5f), 1e-3f);

    // Without time it stands still; after reset it does not adapt.
    checkNear(fixture.measure(dark, 0.0f).ev100, back.ev100, 1e-3f);
    fixture.pass->reset();
    checkNear(fixture.measure(dark, 0.0f).ev100, darkEv, 1e-3f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::ExposurePass: the darkest and the brightest pixels do not count")
{
    ExposureFixture fixture;
    fixture.settings.lowPercentile = 0.1f;
    fixture.settings.highPercentile = 0.9f;
    // A gray wall, with a lamp over 8% of the image and a shadow over another 8%.
    const u32 part = kPixelCount * 8 / 100;
    const auto wall = [part](u32 x, u32 y)
    {
        const u32 pixel = y / 2 * kCounted.width + x / 2; // in the grid of the pixels counted
        return Vec3(pixel < part ? 10000.0f : pixel < 2 * part ? 0.01f : 10.0f);
    };
    const TextureHandle image = fixture.image(wall);
    const f32 wallEv = kay::render::ev100FromLuminance(10.0f);
    checkNear(fixture.measure(image, 0.016f).meteredEv100, wallEv, kBinError);

    // Counted all, the lamp pulls the average up by 8% of its 10 EV and the shadow down as much: the average
    // of the logarithms, not of the luminances.
    fixture.settings.lowPercentile = 0.0f;
    fixture.settings.highPercentile = 1.0f;
    const auto pixels = static_cast<f32>(kPixelCount);
    const f32 average = (static_cast<f32>(part) * kay::render::ev100FromLuminance(10000.0f) +
                         static_cast<f32>(part) * kay::render::ev100FromLuminance(0.01f) +
                         static_cast<f32>(kPixelCount - 2 * part) * wallEv) /
                        pixels;
    checkNear(fixture.measure(image, 0.016f).meteredEv100, average, kBinError);
    // Without the shadow: from the first 8% on.
    fixture.settings.lowPercentile = static_cast<f32>(part) / pixels;
    const f32 withLamp = (static_cast<f32>(part) * kay::render::ev100FromLuminance(10000.0f) +
                          static_cast<f32>(kPixelCount - 2 * part) * wallEv) /
                         static_cast<f32>(kPixelCount - part);
    checkNear(fixture.measure(image, 0.016f).meteredEv100, withLamp, kBinError);
    // Percentiles in the wrong order are brought back to a narrow band: the darkest pixel but one wall.
    fixture.settings.lowPercentile = 0.5f;
    fixture.settings.highPercentile = 0.2f;
    checkNear(fixture.measure(image, 0.016f).meteredEv100, wallEv, kBinError);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::ExposurePass: the exposure stays between the limits, with black and broken pixels too")
{
    ExposureFixture fixture;
    fixture.settings.minEv100 = 2.0f;
    fixture.settings.maxEv100 = 9.0f;
    const TextureHandle dark = fixture.uniformImage(0.01f);
    const TextureHandle bright = fixture.uniformImage(5000.0f);
    const TextureHandle black = fixture.uniformImage(0.0f);
    CHECK(fixture.measure(dark, 0.0f).ev100 == 2.0f);
    fixture.pass->reset();
    CHECK(fixture.measure(bright, 0.0f).ev100 == 9.0f);
    // An image all black asks for the longest exposure.
    const ExposureReading blackReading = fixture.measure(black, 0.0f);
    CHECK(blackReading.meteredEv100 == 2.0f);
    CHECK(blackReading.pixelCount == kPixelCount);

    // Pixels that are not a number count as black ones, and infinite ones as the brightest: the exposure
    // stays a number, the one of the others.
    const TextureHandle broken = fixture.image(
        [](u32 x, u32 y)
        {
            if (y > 0)
            {
                return Vec3(20.0f);
            }
            return Vec3(x % 4 == 0 ? std::numeric_limits<f32>::quiet_NaN()
                                   : std::numeric_limits<f32>::infinity());
        });
    fixture.pass->reset();
    const ExposureReading brokenReading = fixture.measure(broken, 0.0f);
    checkNear(brokenReading.ev100, kay::render::ev100FromLuminance(20.0f), kBinError);
    CHECK(brokenReading.pixelCount == kPixelCount);

    // A third of the image that is not a number, with no percentile to leave it out: the others alone set the
    // exposure.
    fixture.settings.lowPercentile = 0.0f;
    fixture.settings.highPercentile = 1.0f;
    const TextureHandle third = fixture.image(
        [](u32 x, u32) { return Vec3(x % 6 < 2 ? std::numeric_limits<f32>::quiet_NaN() : 20.0f); });
    fixture.pass->reset();
    const ExposureReading thirdReading = fixture.measure(third, 0.0f);
    checkNear(thirdReading.ev100, kay::render::ev100FromLuminance(20.0f), kBinError);
    CHECK(thirdReading.pixelCount == kPixelCount);

    // Beyond the range of the histogram every luminance counts as its largest, whatever the limits: none is
    // lost, not even an infinite one.
    fixture.settings.maxEv100 = ExposureSettings::kMaxEv100;
    for (const f32 luminance : {60000.0f, std::numeric_limits<f32>::infinity()})
    {
        CAPTURE(luminance);
        const TextureHandle beyond = fixture.uniformImage(luminance);
        fixture.pass->reset();
        const ExposureReading beyondReading = fixture.measure(beyond, 0.0f);
        checkNear(beyondReading.meteredEv100, ExposureSettings::kMaxEv100, kBinError);
        CHECK(beyondReading.pixelCount == kPixelCount);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::ExposurePass: the pass Tonemap of the same frame uses its exposure")
{
    ExposureFixture fixture;
    Device& device = *fixture.device;
    const std::vector<std::byte> shader = readShader("tonemap.spv");
    kay::render::TonemapPassDesc tonemapDesc;
    tonemapDesc.shader = shader;
    tonemapDesc.outputFormat = Format::Rgba8Srgb;
    const std::optional<TonemapPass> tonemapPass = TonemapPass::create(device, tonemapDesc);
    REQUIRE(tonemapPass.has_value());

    // The byte of the first pixel of the final image, for an image of one luminance: the exposure starts
    // over, and `factor` multiplies it.
    const auto finalByte = [&](TextureHandle image, f32 factor)
    {
        fixture.pass->reset();
        TexturePool pool(device);
        RenderGraph graph;
        const GraphTexture hdr = graph.importTexture(image, TextureState::ShaderRead, "test: hdr");
        const GraphTexture output =
            graph.createTexture({kImageSize.width, kImageSize.height, Format::Rgba8Srgb,
                                 TextureUsage::CopySource, "test: output"});
        kay::render::TonemapParams params;
        params.exposure = factor;
        params.automaticExposure = fixture.pass->addPass(graph, hdr, kImageSize, fixture.settings, 0.0f);
        CHECK(params.automaticExposure != 0);
        tonemapPass->addPass(graph, hdr, kImageSize, output, kImageSize, params);
        bool executed = false;
        REQUIRE(
            device.submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
        const std::optional<std::vector<std::byte>> bytes = device.readTexture(graph.texture(output), 0);
        REQUIRE(bytes.has_value());
        return static_cast<double>(std::to_integer<u8>(bytes->front()));
    };
    // In the first frame, not in the next: the middle gray for any luminance, within the width of a bin.
    const double gray = kay::tests::tonemap::srgbSteps(0.18);
    for (const f32 luminance : {0.05f, 12.0f, 900.0f})
    {
        CAPTURE(luminance);
        const TextureHandle image = fixture.uniformImage(luminance);
        CHECK(std::abs(finalByte(image, 1.0f) - gray) <= 3.0);
        device.destroyTexture(image);
    }
    // The exposure of the parameters multiplies it: the compensation of the Renderer.
    const TextureHandle image = fixture.uniformImage(12.0f);
    CHECK(std::abs(finalByte(image, 2.0f) - kay::tests::tonemap::srgbSteps(2.0 * 0.18)) <= 5.0);
    CHECK(std::abs(finalByte(image, 0.25f) - kay::tests::tonemap::srgbSteps(0.25 * 0.18)) <= 3.0);
    checkNoMessages(device);
}
