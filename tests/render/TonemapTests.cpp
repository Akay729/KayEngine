// SPDX-License-Identifier: MIT
// The tonemapping. On the GPU, tests/shaders/tonemap_test.slang runs the functions of
// shaders/common/tonemap.slang and shaders/common/exposure.slang on a table of cases, and the results must
// match the C++ reference of TonemapReference.h. On the CPU only, the reference itself: PBR Neutral leaves
// the colors below its compression as they are, every curve grows and stays between 0 and 1. Then the pass
// "Tonemap" (render::TonemapPass), which draws images made by the test into an sRGB texture read back
// afterwards: the bytes it writes, the orientation of the image, the dithering.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <glm/gtc/packing.hpp>

#include "TonemapReference.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/TexturePool.h"
#include "kay/render/TonemapPass.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif
#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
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
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::render::TonemapParams;
using kay::render::TonemapPass;
using kay::render::Tonemapper;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::tonemap::DVec3;
namespace tonemap = kay::tests::tonemap;

// Mirror of TonemapCase in tests/shaders/tonemap_test.slang: 32 bytes, scalar layout.
struct TonemapCase
{
    Vec3 color{0.0f};
    f32 noise = 0.0f;
    std::array<f32, 2> pixel{};
    f32 ev100 = 0.0f;
    f32 luminance = 1.0f;
};
static_assert(sizeof(TonemapCase) == 32 && offsetof(TonemapCase, ev100) == 24);

// Mirror of TonemapResult in tests/shaders/tonemap_test.slang: 64 bytes.
struct TonemapResult
{
    Vec3 pbrNeutral{0.0f};
    Vec3 aces{0.0f};
    Vec3 none{0.0f};
    Vec3 dithered{0.0f};
    f32 ditherNoise = 0.0f;
    f32 luminance = 0.0f;
    f32 exposure = 0.0f;
    f32 ev100 = 0.0f;
};
static_assert(sizeof(TonemapResult) == 64 && offsetof(TonemapResult, dithered) == 36 &&
              offsetof(TonemapResult, ev100) == 60);

// Mirror of the push constants of tonemap_test.slang.
struct TonemapTestConstants
{
    u64 cases = 0;   // Device::bufferAddress of the TonemapCase array
    u64 results = 0; // of the TonemapResult array, as long
    u32 count = 0;
    u32 padding = 0;
};

[[nodiscard]] std::optional<Device> createTestDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// Runs csMain on `cases` and returns its results.
[[nodiscard]] std::vector<TonemapResult> runCases(Device& device, std::span<const TonemapCase> cases)
{
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "tonemap_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.debugName = "test: tonemapping";
    const kay::rhi::PipelineHandle pipeline = device.createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());
    kay::rhi::BufferDesc bufferDesc;
    bufferDesc.size = cases.size_bytes();
    bufferDesc.debugName = "test: cases";
    const kay::rhi::BufferHandle caseBuffer = device.createBuffer(bufferDesc);
    bufferDesc.size = cases.size() * sizeof(TonemapResult);
    bufferDesc.debugName = "test: results";
    const kay::rhi::BufferHandle resultBuffer = device.createBuffer(bufferDesc);
    REQUIRE(caseBuffer.isValid());
    REQUIRE(resultBuffer.isValid());
    REQUIRE(device.uploadBuffer(caseBuffer, 0, std::as_bytes(cases)));
    TonemapTestConstants constants;
    constants.cases = device.bufferAddress(caseBuffer);
    constants.results = device.bufferAddress(resultBuffer);
    constants.count = static_cast<u32>(cases.size());
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((constants.count + 63) / 64);
        }));
    std::vector<TonemapResult> results(cases.size());
    REQUIRE(device.readBuffer(resultBuffer, 0, std::as_writable_bytes(std::span(results))));
    device.destroyPipeline(pipeline);
    device.destroyBuffer(caseBuffer);
    device.destroyBuffer(resultBuffer);
    return results;
}

// The largest difference between the channels of two colors.
[[nodiscard]] double largestDifference(const DVec3& a, const DVec3& b)
{
    const DVec3 difference = glm::abs(a - b);
    return std::max({difference.x, difference.y, difference.z});
}

// The device, the pass and its sRGB target of kSize pixels on each side, destroyed in the reverse order.
// kSize is no power of two, as no screen is: dividing by it is not exact on every GPU.
constexpr u32 kSize = 90;

struct TonemapFixture
{
    std::optional<Device> device;
    std::optional<TonemapPass> pass;
    TextureHandle target;

    TonemapFixture()
    {
        device = createTestDevice();
        REQUIRE(device.has_value());
        const std::optional<std::vector<std::byte>> shader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "tonemap.spv");
        REQUIRE(shader.has_value());
        kay::render::TonemapPassDesc desc;
        desc.shader = *shader;
        desc.outputFormat = Format::Rgba8Srgb;
        pass = TonemapPass::create(*device, desc);
        REQUIRE(pass.has_value());
        kay::rhi::TextureDesc targetDesc;
        targetDesc.width = kSize;
        targetDesc.height = kSize;
        targetDesc.format = Format::Rgba8Srgb;
        targetDesc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
        targetDesc.debugName = "test: tonemapped image";
        target = device->createTexture(targetDesc);
        REQUIRE(target.isValid());
    }
};

// The pixels of an image with `size` pixels on each side, in half floats as hdr: pixel (x, y) is color(x, y).
using ImageColor = std::function<Vec3(u32, u32)>;

[[nodiscard]] TextureHandle createImage(Device& device, u32 size, const ImageColor& color)
{
    kay::rhi::TextureDesc desc;
    desc.width = size;
    desc.height = size;
    desc.format = Format::Rgba16Float;
    desc.usage = TextureUsage::Sampled;
    desc.debugName = "test: hdr";
    const TextureHandle texture = device.createTexture(desc);
    REQUIRE(texture.isValid());
    std::vector<u16> halves;
    halves.reserve(usize{size} * size * 4);
    for (u32 y = 0; y < size; ++y)
    {
        for (u32 x = 0; x < size; ++x)
        {
            const Vec3 value = color(x, y);
            for (const f32 channel : {value.r, value.g, value.b, 1.0f})
            {
                halves.push_back(glm::packHalf1x16(channel));
            }
        }
    }
    REQUIRE(device.uploadTexture(texture, 0, std::as_bytes(std::span(halves))));
    return texture;
}

// A value as `hdr` holds it.
[[nodiscard]] double stored(f32 value)
{
    return static_cast<double>(kay::math::halfToFloat(glm::packHalf1x16(value)));
}

// Draws `image`, with `size` pixels on each side, with the pass and returns the bytes of the target, RGBA,
// row by row.
[[nodiscard]] std::vector<std::byte> draw(TonemapFixture& fixture, TextureHandle image, u32 size,
                                          const TonemapParams& params)
{
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;
    const GraphTexture source = graph.importTexture(image, TextureState::ShaderRead, "test: hdr");
    const GraphTexture output =
        graph.importTexture(fixture.target, TextureState::ColorAttachment, "test: tonemapped image");
    fixture.pass->addPass(graph, source, {size, size}, output, {kSize, kSize}, params);
    CHECK(std::string(graph.passName(0)) == "Tonemap");
    bool executed = false;
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(fixture.target, TextureState::ColorAttachment);
            executed = graph.execute(pool, commands);
        }));
    REQUIRE(executed);
    std::optional<std::vector<std::byte>> bytes = device.readTexture(fixture.target, 0);
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() == usize{kSize} * kSize * 4);
    return std::move(*bytes);
}

// The filter of Mitchell and Netravali as their article gives it, with B = C = 1/3.
[[nodiscard]] double mitchell(double x)
{
    constexpr double kB = 1.0 / 3.0;
    constexpr double kC = 1.0 / 3.0;
    const double d = std::abs(x);
    if (d < 1.0)
    {
        return ((12.0 - 9.0 * kB - 6.0 * kC) * d * d * d + (-18.0 + 12.0 * kB + 6.0 * kC) * d * d +
                (6.0 - 2.0 * kB)) /
               6.0;
    }
    return d < 2.0 ? ((-kB - 6.0 * kC) * d * d * d + (6.0 * kB + 30.0 * kC) * d * d +
                      (-12.0 * kB - 48.0 * kC) * d + (8.0 * kB + 24.0 * kC)) /
                         6.0
                   : 0.0;
}

// What the pass makes of the texels of a larger image under pixel (x, y) of the output: their mean, with the
// filter `weight` of the distance in pixels of the output, where each texel counts the less the brighter it
// is; never beyond the darkest and the brightest of those less than a pixel away.
[[nodiscard]] DVec3 reduced(const std::vector<DVec3>& image, u32 size, u32 x, u32 y, double exposure,
                            const std::function<double(double)>& weight)
{
    const double ratio = static_cast<double>(size) / kSize;
    const auto distance = [ratio](u32 texel, u32 pixel)
    {
        return (texel + 0.5) / ratio - (pixel + 0.5);
    };
    DVec3 sum(0.0);
    double total = 0.0;
    DVec3 lowest(1e30);
    DVec3 highest(0.0);
    for (u32 row = 0; row < size; ++row)
    {
        const double dy = distance(row, y);
        for (u32 column = 0; column < size && std::abs(dy) < 2.0; ++column)
        {
            const double dx = distance(column, x);
            const DVec3& color = image[usize{row} * size + column];
            const double luminance = 0.2126 * color.x + 0.7152 * color.y + 0.0722 * color.z;
            const double count = weight(dx) * weight(dy) / (1.0 + luminance * exposure);
            sum += color * count;
            total += count;
            if (std::abs(dx) < 1.0 && std::abs(dy) < 1.0)
            {
                lowest = glm::min(lowest, color);
                highest = glm::max(highest, color);
            }
        }
    }
    return glm::clamp(sum / std::max(total, 1e-6), lowest, highest);
}

[[nodiscard]] double byteAt(const std::vector<std::byte>& bytes, u32 x, u32 y, usize channel)
{
    return static_cast<double>(std::to_integer<u8>(bytes[(usize{y} * kSize + x) * 4 + channel]));
}

} // namespace

TEST_CASE("Tonemapping: the curves of the shaders match the C++ reference")
{
    // Every combination of these channels: black, the darkest colors, those around the start of the
    // compression of PBR Neutral, the bright ones and the brightest that hdr can hold.
    constexpr std::array<f32, 13> kChannels = {0.0f, 0.01f, 0.05f, 0.08f, 0.2f,   0.5f,    0.76f,
                                               0.8f, 1.0f,  2.0f,  10.0f, 100.0f, 32752.0f};
    std::vector<TonemapCase> cases;
    for (const f32 r : kChannels)
    {
        for (const f32 g : kChannels)
        {
            for (const f32 b : kChannels)
            {
                TonemapCase c;
                c.color = Vec3(r, g, b);
                const auto index = static_cast<f32>(cases.size());
                c.ev100 = -8.0f + 26.0f * index / 2197.0f;
                c.luminance = std::exp2(-11.0f + 26.0f * index / 2197.0f);
                cases.push_back(c);
            }
        }
    }
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<TonemapResult> results = runCases(*device, cases);
    u32 wrong = 0;
    for (usize i = 0; i < cases.size(); ++i)
    {
        const DVec3 color(cases[i].color);
        const double neutral = largestDifference(DVec3(results[i].pbrNeutral), tonemap::pbrNeutral(color));
        const double aces = largestDifference(DVec3(results[i].aces), tonemap::aces(color));
        const double none = largestDifference(DVec3(results[i].none), tonemap::none(color));
        const double luminance = 0.2126 * color.x + 0.7152 * color.y + 0.0722 * color.z;
        const double exposure = 1.0 / (1.2 * std::exp2(static_cast<double>(cases[i].ev100)));
        const double ev100 = std::log2(static_cast<double>(cases[i].luminance) / (1.2 * 0.18));
        const bool right =
            neutral <= 1e-5 && aces <= 1e-5 && none == 0.0 &&
            std::abs(static_cast<double>(results[i].luminance) - luminance) <= 1e-6 * luminance &&
            std::abs(static_cast<double>(results[i].exposure) - exposure) <= 1e-5 * exposure &&
            std::abs(static_cast<double>(results[i].ev100) - ev100) <= 1e-4;
        if (!right && wrong++ == 0)
        {
            // The first case that differs.
            CAPTURE(color.x);
            CAPTURE(color.y);
            CAPTURE(color.z);
            CAPTURE(neutral);
            CAPTURE(aces);
            CAPTURE(none);
            CAPTURE(results[i].exposure);
            CAPTURE(results[i].ev100);
            CHECK(right);
        }
    }
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("Tonemapping: PBR Neutral leaves the colors below the compression as they are")
{
    // A color with a channel at 0 does not change at all.
    for (const DVec3& color : {DVec3(0.0), DVec3(0.5, 0.0, 0.1), DVec3(0.0, 0.76, 0.3), DVec3(0.2, 0.7, 0.0)})
    {
        CAPTURE(color.x);
        CAPTURE(color.y);
        CAPTURE(color.z);
        CHECK(largestDifference(tonemap::pbrNeutral(color), color) <= 1e-12);
    }
    // Any other color loses what a dielectric reflects at normal incidence, 0.04 at most, the same from every
    // channel: the light of the specular reflection that a rendering adds to the base color.
    for (const DVec3& color : {DVec3(0.5), DVec3(0.08, 0.4, 0.8), DVec3(0.7, 0.2, 0.3)})
    {
        CAPTURE(color.x);
        CHECK(largestDifference(tonemap::pbrNeutral(color), color - 0.04) <= 1e-12);
    }
    CHECK(largestDifference(tonemap::pbrNeutral(DVec3(0.04)), DVec3(0.01)) <= 1e-12);
    // Above, the bright colors are compressed and fade to white: a white of 1 becomes 0.869.
    CHECK(tonemap::pbrNeutral(DVec3(1.0)).x == doctest::Approx(0.8691).epsilon(1e-4));
    const DVec3 red = tonemap::pbrNeutral(DVec3(100.0, 1.0, 1.0));
    CHECK(red.x > 0.99);
    CHECK(red.y > 0.9);
}

TEST_CASE("Tonemapping: every curve grows and stays between 0 and 1")
{
    const std::array<std::function<DVec3(const DVec3&)>, 3> curves = {tonemap::pbrNeutral, tonemap::aces,
                                                                      tonemap::none};
    for (usize index = 0; index < curves.size(); ++index)
    {
        CAPTURE(index);
        double previous = -1.0;
        u32 wrong = 0;
        u32 steps = 0;
        // Grays from black to the brightest hdr can hold, in steps of 1%.
        for (double gray = 1e-4; gray < 32752.0; gray *= 1.01)
        {
            const DVec3 color = curves[index](DVec3(gray));
            const double lowest = std::min({color.x, color.y, color.z});
            const double highest = std::max({color.x, color.y, color.z});
            // A gray stays gray; below 1 the curves grow, and above they may have reached white.
            const bool grows = gray < 0.99 && lowest > 0.0 ? lowest > previous : lowest >= previous - 1e-9;
            wrong += grows && lowest >= 0.0 && highest <= 1.0 && highest - lowest < 1e-4 ? 0u : 1u;
            previous = lowest;
            ++steps;
        }
        CHECK(steps > 1000u);
        CHECK(wrong == 0u);
        CHECK(previous > 0.99);
    }
    // ACES gives a white of 1 the gray of film.
    CHECK(tonemap::aces(DVec3(1.0)).x == doctest::Approx(0.6191).epsilon(1e-4));
}

TEST_CASE("Tonemapping: the dithering stays within half a step of 8 bits and averages to nothing")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    // Every one of the 256 steps of an sRGB byte, with a noise just below half a step: the byte stays.
    std::vector<TonemapCase> cases;
    for (u32 byte = 0; byte < 256; ++byte)
    {
        for (const f32 noise : {-0.49f, 0.0f, 0.49f})
        {
            TonemapCase c;
            c.color = Vec3(static_cast<f32>(tonemap::srgbToLinear(byte / 255.0)));
            c.noise = noise;
            cases.push_back(c);
        }
    }
    std::vector<TonemapResult> results = runCases(*device, cases);
    u32 changed = 0;
    for (usize i = 0; i < cases.size(); ++i)
    {
        const double steps = tonemap::srgbSteps(static_cast<double>(results[i].dithered.x));
        changed += std::lround(steps) == static_cast<long>(i / 3) ? 0u : 1u;
    }
    CHECK(changed == 0u);

    // The noise of a 64 x 64 square of pixels: all between -0.5 and 0.5, evenly spread, with an average of 0.
    cases.clear();
    for (u32 y = 0; y < 64; ++y)
    {
        for (u32 x = 0; x < 64; ++x)
        {
            TonemapCase c;
            c.pixel = {static_cast<f32>(x) + 0.5f, static_cast<f32>(y) + 0.5f};
            cases.push_back(c);
        }
    }
    results = runCases(*device, cases);
    double sum = 0.0;
    std::array<u32, 8> counts{};
    u32 outside = 0;
    for (const TonemapResult& result : results)
    {
        const auto noise = static_cast<double>(result.ditherNoise);
        outside += noise >= -0.5 && noise < 0.5 ? 0u : 1u;
        sum += noise;
        ++counts[static_cast<usize>(std::clamp((noise + 0.5) * 8.0, 0.0, 7.0))];
    }
    CHECK(outside == 0u);
    CHECK(std::abs(sum / 4096.0) < 0.01);
    for (const u32 count : counts)
    {
        CHECK(count > 512u - 60u);
        CHECK(count < 512u + 60u);
    }
    checkNoMessages(*device);
}

TEST_CASE("render::TonemapPass: it writes the exposed color through the curve, in sRGB")
{
    TonemapFixture fixture;
    // From black to 16 from left to right, in four bands of colors from top to bottom.
    const auto color = [](u32 x, u32 y)
    {
        const f32 value = 16.0f * std::pow(static_cast<f32>(x) / (kSize - 1), 4.0f);
        constexpr std::array<std::array<f32, 3>, 4> kTints = {
            {{1.0f, 1.0f, 1.0f}, {1.0f, 0.3f, 0.1f}, {0.2f, 1.0f, 0.4f}, {0.1f, 0.2f, 1.0f}}};
        const std::array<f32, 3>& tint = kTints[y * 4 / kSize];
        return Vec3(value * tint[0], value * tint[1], value * tint[2]);
    };
    const TextureHandle image = createImage(*fixture.device, kSize, color);

    const std::array<std::function<DVec3(const DVec3&)>, 3> curves = {tonemap::pbrNeutral, tonemap::aces,
                                                                      tonemap::none};
    constexpr f32 kExposure = 0.25f;
    for (usize index = 0; index < curves.size(); ++index)
    {
        CAPTURE(index);
        TonemapParams params;
        params.tonemapper = kay::render::kTonemappers[index];
        params.exposure = kExposure;
        const std::vector<std::byte> bytes = draw(fixture, image, kSize, params);
        double worst = 0.0;
        for (u32 y = 0; y < kSize; ++y)
        {
            for (u32 x = 0; x < kSize; ++x)
            {
                const Vec3 source = color(x, y);
                const DVec3 expected =
                    curves[index](static_cast<double>(kExposure) *
                                  DVec3(stored(source.r), stored(source.g), stored(source.b)));
                for (kay::math::Vec3::length_type channel = 0; channel < 3; ++channel)
                {
                    worst = std::max(worst, std::abs(byteAt(bytes, x, y, static_cast<usize>(channel)) -
                                                     tonemap::srgbSteps(expected[channel])));
                }
            }
        }
        // Half a step is the rounding; some drivers add a fraction of a step with their own sRGB curve.
        CHECK(worst <= 1.0);
    }
    fixture.device->destroyTexture(image);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::TonemapPass: a smaller image fills the output, its first row at the top")
{
    TonemapFixture fixture;
    // 2 x 2 pixels, one for each quarter of the output; near its corners the filter reads only theirs.
    const std::array<Vec3, 4> corners = {Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f),
                                         Vec3(0.0f, 0.0f, 1.0f), Vec3(1.0f, 1.0f, 1.0f)};
    const TextureHandle image =
        createImage(*fixture.device, 2, [&corners](u32 x, u32 y) { return corners[2 * y + x]; });
    const std::vector<std::byte> bytes = draw(fixture, image, 2, TonemapParams{});
    for (u32 corner = 0; corner < 4; ++corner)
    {
        CAPTURE(corner);
        const u32 x = corner % 2 == 0 ? 4 : kSize - 5;
        const u32 y = corner < 2 ? 4 : kSize - 5;
        for (Vec3::length_type channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            CHECK(byteAt(bytes, x, y, static_cast<usize>(channel)) ==
                  255.0 * static_cast<double>(corners[corner][channel]));
        }
    }
    fixture.device->destroyTexture(image);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::TonemapPass: the dithering mixes the two nearest steps, in the right proportion")
{
    TonemapFixture fixture;
    // A dark gray a quarter of the way between two steps of 8 bits: without dithering it is the lower one
    // everywhere, with it a quarter of the pixels get the higher one.
    constexpr double kSteps = 20.25;
    const auto gray = static_cast<f32>(tonemap::srgbToLinear(kSteps / 255.0));
    const TextureHandle image = createImage(*fixture.device, kSize, [gray](u32, u32) { return Vec3(gray); });
    TonemapParams params;
    const std::vector<std::byte> plain = draw(fixture, image, kSize, params);
    params.dithering = true;
    const std::vector<std::byte> dithered = draw(fixture, image, kSize, params);
    double plainSum = 0.0;
    double ditheredSum = 0.0;
    double lowest = 255.0;
    double highest = 0.0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const double value = byteAt(dithered, x, y, 0);
            plainSum += byteAt(plain, x, y, 0);
            ditheredSum += value;
            lowest = std::min(lowest, value);
            highest = std::max(highest, value);
        }
    }
    constexpr double kPixels = static_cast<double>(kSize) * kSize;
    CHECK(plainSum / kPixels == 20.0);
    CHECK(lowest == 20.0);
    CHECK(highest == 21.0);
    // Some GPUs round to the steps with an approximation of the sRGB curve, off by a tenth of a step.
    CHECK(std::abs(ditheredSum / kPixels - tonemap::srgbSteps(stored(gray))) < 0.15);
    // The same noise in every frame: a still image does not flicker.
    CHECK(draw(fixture, image, kSize, params) == dithered);
    fixture.device->destroyTexture(image);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::TonemapPass: a larger image is averaged under each pixel, as in the C++ reference")
{
    TonemapFixture fixture;
    u32 size = 2 * kSize;
    std::function<double(double)> weight = [](double x)
    {
        return std::abs(x) < 0.5 ? 1.0 : 0.0;
    };
    SUBCASE("twice as large, the 4 texels of the pixel") {}
    SUBCASE("1.41 times, with the filter of Mitchell and Netravali")
    {
        size = 127;
        weight = mitchell;
    }
    SUBCASE("1.94 times")
    {
        size = 175;
        weight = mitchell;
    }
    // Colors without an order, a tenth of them lamps: the worst image there can be.
    std::mt19937 random(7);
    const auto next = [&random]
    {
        return static_cast<f32>(random() % 1024) / 1023.0f;
    };
    std::vector<DVec3> colors;
    const TextureHandle image = createImage(*fixture.device, size,
                                            [&](u32, u32)
                                            {
                                                const f32 scale = random() % 10 == 0 ? 60.0f : 0.8f;
                                                const f32 r = next() * scale;
                                                const f32 g = next() * scale;
                                                const f32 b = next() * scale;
                                                colors.emplace_back(stored(r), stored(g), stored(b));
                                                return Vec3(r, g, b);
                                            });
    TonemapParams params;
    params.exposure = 0.5f;
    const std::vector<std::byte> bytes = draw(fixture, image, size, params);
    u32 wrong = 0;
    // At 8 texels or more from the sides, beyond which the pass repeats the last texel.
    for (u32 y = 4; y < kSize - 4; ++y)
    {
        for (u32 x = 4; x < kSize - 4; ++x)
        {
            const DVec3 expected = reduced(colors, size, x, y, 0.5, weight) * 0.5;
            for (DVec3::length_type channel = 0; channel < 3; ++channel)
            {
                const double steps = tonemap::srgbSteps(expected[channel]);
                wrong += std::abs(byteAt(bytes, x, y, static_cast<usize>(channel)) - steps) < 0.75 ? 0u : 1u;
            }
        }
    }
    CHECK(wrong == 0u);
    fixture.device->destroyTexture(image);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::TonemapPass: a lamp in a dark image does not darken or blind the pixels around it")
{
    TonemapFixture fixture;
    for (const u32 size : {2 * kSize, 127u})
    {
        CAPTURE(size);
        const u32 lamp = size / 2;
        const TextureHandle image =
            createImage(*fixture.device, size, [lamp](u32 x, u32 y)
                        { return Vec3(x - lamp < 3 && y - lamp < 3 ? 30000.0f : 0.05f); });
        const std::vector<std::byte> bytes = draw(fixture, image, size, TonemapParams{});
        const double dark = byteAt(bytes, 2, 2, 0);
        CHECK(std::abs(dark - tonemap::srgbSteps(0.05)) < 0.75);
        u32 darker = 0;
        u32 lit = 0;
        for (u32 y = 0; y < kSize; ++y)
        {
            for (u32 x = 0; x < kSize; ++x)
            {
                darker += byteAt(bytes, x, y, 0) < dark ? 1u : 0u;
                lit += byteAt(bytes, x, y, 0) > dark ? 1u : 0u;
            }
        }
        CHECK(darker == 0u);
        CHECK(lit >= 1u);
        CHECK(lit <= 16u); // the lamp and the pixels it touches
        fixture.device->destroyTexture(image);
    }
    checkNoMessages(*fixture.device);
}
