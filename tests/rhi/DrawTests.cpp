// SPDX-License-Identifier: MIT
// Drawing and compute: pipelines, command lists, transitions, the frame's command list, the pipeline cache
// and the anisotropy of the surface sampler. Most tests draw without a window into small textures and read
// the pixels back. They need a Vulkan 1.3 driver; a software one (Mesa's llvmpipe) is enough. The shaders are
// tests/shaders/buffer_test.slang, draw_test.slang, fullscreen_test.slang, sampling_test.slang and
// mesh_test.slang.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/Mesh.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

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
using kay::rhi::BlendMode;
using kay::rhi::BufferDesc;
using kay::rhi::BufferHandle;
using kay::rhi::ColorTarget;
using kay::rhi::CommandList;
using kay::rhi::ComputePipelineDesc;
using kay::rhi::CullMode;
using kay::rhi::DepthTarget;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::GraphicsPipelineDesc;
using kay::rhi::LoadOp;
using kay::rhi::PipelineHandle;
using kay::rhi::RenderingDesc;
using kay::rhi::TextureBarrier;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::ExpectedErrors;
using kay::tests::PresentFixture;
using kay::tests::ScratchDirectory;

constexpr u32 kTargetSize = 64;
constexpr std::array<f32, 4> kClearColor = {0.0f, 0.0f, 0.0f, 1.0f};

// Mirror of the push constants of tests/shaders/draw_test.slang: 48 bytes, scalar layout.
struct RectConstants
{
    std::array<f32, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<f32, 4> rect{-1.0f, -1.0f, 1.0f, 1.0f}; // the whole target
    f32 depth = 0.5f;
    u32 storageTexture = 0;
    std::array<u32, 2> padding{};
};
static_assert(sizeof(RectConstants) == 48);

// Mirror of the push constants of tests/shaders/mesh_test.slang: 80 bytes, scalar layout.
struct MeshConstants
{
    std::array<f32, 16> clipFromObject{}; // column-major
    u64 vertices = 0;
    u32 albedoTexture = 0;
    u32 padding = 0;
};
static_assert(sizeof(MeshConstants) == 80);
static_assert(offsetof(MeshConstants, vertices) == 64);

// Mirror of the push constants of tests/shaders/sampling_test.slang: 8 bytes, scalar layout.
struct SamplingConstants
{
    u32 texture = 0;
    f32 stretch = 1.0f;
};
static_assert(sizeof(SamplingConstants) == 8);

// Mirror of the push constants of tests/shaders/fullscreen_test.slang: 4 bytes.
struct FullscreenConstants
{
    u32 sourceTexture = 0;
};
static_assert(sizeof(FullscreenConstants) == 4);

// Mirror of the push constants of tests/shaders/shadow_compare_test.slang: 16 bytes, scalar layout.
struct CompareConstants
{
    u32 texture = 0;
    f32 depth = 0.0f;
    std::array<f32, 2> offset{0.0f, 0.0f};
};
static_assert(sizeof(CompareConstants) == 16);

// Mirror of the push constants of tests/shaders/buffer_test.slang: 20 bytes, and 4 of padding here.
struct StepConstants
{
    u64 source = 0; // Device::bufferAddress
    u64 destination = 0;
    u32 count = 0;
    u32 padding = 0;
};

struct Rgba8
{
    u8 r = 0;
    u8 g = 0;
    u8 b = 0;
    u8 a = 0;
    friend bool operator==(const Rgba8&, const Rgba8&) = default;
};

std::ostream& operator<<(std::ostream& stream, const Rgba8& pixel)
{
    return stream << '(' << int{pixel.r} << ", " << int{pixel.g} << ", " << int{pixel.b} << ", "
                  << int{pixel.a} << ')';
}

[[nodiscard]] Rgba8 pixelAt(const std::vector<std::byte>& pixels, u32 x, u32 y)
{
    const usize offset = (usize{y} * kTargetSize + x) * 4;
    return {std::to_integer<u8>(pixels[offset]), std::to_integer<u8>(pixels[offset + 1]),
            std::to_integer<u8>(pixels[offset + 2]), std::to_integer<u8>(pixels[offset + 3])};
}

// Equal within one step per channel, for filtered values.
[[nodiscard]] bool near(Rgba8 actual, Rgba8 expected)
{
    const auto close = [](u8 a, u8 b)
    {
        return std::abs(int{a} - int{b}) <= 1;
    };
    return close(actual.r, expected.r) && close(actual.g, expected.g) && close(actual.b, expected.b) &&
           close(actual.a, expected.a);
}

// RGBA8 texels of a width x height image whose texel (x, y) is texel(x, y).
template <typename Texel>
[[nodiscard]] std::vector<std::byte> makeTexels(u32 width, u32 height, Texel texel)
{
    std::vector<std::byte> texels;
    texels.reserve(usize{width} * height * 4);
    for (u32 y = 0; y < height; ++y)
    {
        for (u32 x = 0; x < width; ++x)
        {
            const Rgba8 value = texel(x, y);
            texels.push_back(std::byte{value.r});
            texels.push_back(std::byte{value.g});
            texels.push_back(std::byte{value.b});
            texels.push_back(std::byte{value.a});
        }
    }
    return texels;
}

// Counts the pixels of an RGBA8 readback that differ from what `expected(x, y)` says, and remembers the
// first one.
template <typename Expected>
[[nodiscard]] u32 countWrongPixels(const std::vector<std::byte>& pixels, Expected expected,
                                   std::string& first)
{
    u32 wrong = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        for (u32 x = 0; x < kTargetSize; ++x)
        {
            const Rgba8 actual = pixelAt(pixels, x, y);
            const Rgba8 wanted = expected(x, y);
            if (actual != wanted)
            {
                if (wrong == 0)
                {
                    first = std::to_string(x) + "," + std::to_string(y);
                }
                ++wrong;
            }
        }
    }
    return wrong;
}

[[nodiscard]] std::optional<Device> createTestDevice(const std::filesystem::path& pipelineCache = {})
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    desc.pipelineCachePath = pipelineCache;
    return Device::create(desc);
}

[[nodiscard]] std::vector<std::byte> readShader(std::string_view directory, std::string_view name)
{
    std::optional<std::vector<std::byte>> bytes =
        kay::readBinaryFile(std::filesystem::path(directory) / std::filesystem::path(name));
    return bytes.value_or(std::vector<std::byte>{});
}

[[nodiscard]] TextureHandle createTexture(Device& device, Format format, TextureUsage usage, const char* name)
{
    TextureDesc desc;
    desc.width = kTargetSize;
    desc.height = kTargetSize;
    desc.format = format;
    desc.usage = usage;
    desc.debugName = name;
    return device.createTexture(desc);
}

[[nodiscard]] PipelineHandle createRectPipeline(Device& device, const std::vector<std::byte>& shader,
                                                Format colorFormat, CullMode cullMode, bool depth,
                                                BlendMode blend = BlendMode::Opaque, bool depthBias = false)
{
    GraphicsPipelineDesc desc;
    desc.shader = shader;
    desc.vertexEntryPoint = "vsRect";
    desc.fragmentEntryPoint = "psRect";
    desc.colorFormats = {colorFormat};
    desc.cullMode = cullMode;
    desc.blend = blend;
    if (depth)
    {
        desc.depthFormat = Format::D32Float;
        desc.depthTest = true;
        desc.depthWrite = true;
        desc.depthBias = depthBias;
    }
    desc.debugName = "test: rectangle";
    return device.createGraphicsPipeline(desc);
}

// Begins a rendering into `color`, cleared to kClearColor, and `depth` if valid, cleared to the far plane.
void beginRendering(CommandList& commands, TextureHandle color, TextureHandle depth = {})
{
    RenderingDesc rendering;
    rendering.colorTargets[0] = ColorTarget{color, LoadOp::Clear, kClearColor, {}};
    rendering.depthTarget = DepthTarget{depth, LoadOp::Clear, 0.0f, {}};
    commands.beginRendering(rendering);
}

void drawRect(CommandList& commands, const RectConstants& constants)
{
    commands.pushConstants(constants);
    commands.draw(6);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// Records every message logged from Info up, to check the ones a test expects. The test runner logs only
// warnings and errors, so the level goes down to Info meanwhile.
struct LogCapture
{
    LogCapture() : id(kay::addLogSink(&LogCapture::record, this)) {}
    ~LogCapture() { kay::removeLogSink(id); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    [[nodiscard]] bool contains(std::string_view text) const
    {
        for (const std::string& message : messages)
        {
            if (message.find(text) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    static void record(const kay::LogRecord& entry, void* userData)
    {
        static_cast<LogCapture*>(userData)->messages.emplace_back(entry.message);
    }

    kay::tests::ScopedLogLevel level{kay::LogLevel::Info};
    std::vector<std::string> messages;
    kay::LogSinkId id;
};

} // namespace

TEST_CASE("rhi::CommandList: a rectangle drawn without a window covers the pixels it should")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());

    const TextureHandle target =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const PipelineHandle culledBack =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, false);
    const PipelineHandle culledFront =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Front, false);
    REQUIRE(target.isValid());
    REQUIRE(culledBack.isValid());
    REQUIRE(culledFront.isValid());
    CHECK(device->isAlive(culledBack));

    RectConstants rect;
    rect.color = {1.0f, 0.2f, 0.6f, 1.0f};
    const Rgba8 rectColor{255, 51, 153, 255};
    const Rgba8 clearColor{0, 0, 0, 255};
    std::string firstWrong;

    SUBCASE("the whole target")
    {
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                beginRendering(commands, target);
                commands.bindPipeline(culledBack);
                drawRect(commands, rect);
                commands.endRendering();
            }));
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
        const u32 wrong = countWrongPixels(*pixels, [&](u32, u32) { return rectColor; }, firstWrong);
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    }

    SUBCASE("Y goes up: the upper half in normalized coordinates is the first rows of the image")
    {
        rect.rect = {-1.0f, 0.0f, 1.0f, 1.0f};
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                beginRendering(commands, target);
                commands.bindPipeline(culledBack);
                drawRect(commands, rect);
                commands.endRendering();
            }));
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
        const u32 wrong = countWrongPixels(
            *pixels, [&](u32, u32 y) { return y < kTargetSize / 2 ? rectColor : clearColor; }, firstWrong);
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    }

    SUBCASE("counter-clockwise triangles are front faces")
    {
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                beginRendering(commands, target);
                commands.bindPipeline(culledFront);
                drawRect(commands, rect);
                commands.endRendering();
            }));
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
        const u32 wrong = countWrongPixels(*pixels, [&](u32, u32) { return clearColor; }, firstWrong);
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    }

    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: with reversed Z the nearer rectangle wins in any order")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle color =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const TextureHandle depth =
        createTexture(*device, Format::D32Float, TextureUsage::DepthAttachment | TextureUsage::CopySource,
                      "test: depth target");
    const PipelineHandle pipeline =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, true);
    REQUIRE(color.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(pipeline.isValid());

    // Left half: the near rectangle first. Right half: the far one first.
    RectConstants nearLeft;
    nearLeft.color = {0.0f, 1.0f, 0.0f, 1.0f};
    nearLeft.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
    nearLeft.depth = 0.75f;
    RectConstants farLeft = nearLeft;
    farLeft.color = {1.0f, 0.0f, 0.0f, 1.0f};
    farLeft.depth = 0.25f;
    RectConstants nearRight = nearLeft;
    nearRight.rect = {0.0f, -1.0f, 1.0f, 1.0f};
    RectConstants farRight = farLeft;
    farRight.rect = nearRight.rect;

    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(color, TextureState::ColorAttachment);
            commands.transition(depth, TextureState::DepthAttachment);
            beginRendering(commands, color, depth);
            commands.bindPipeline(pipeline);
            drawRect(commands, nearLeft);
            drawRect(commands, farLeft);
            drawRect(commands, farRight);
            drawRect(commands, nearRight);
            commands.endRendering();
        }));

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(color, 0);
    REQUIRE(pixels.has_value());
    std::string firstWrong;
    const u32 wrong = countWrongPixels(*pixels, [](u32, u32) { return Rgba8{0, 255, 0, 255}; }, firstWrong);
    CAPTURE(firstWrong);
    CHECK(wrong == 0u);

    // The depth target keeps the nearer depth everywhere.
    const std::optional<std::vector<std::byte>> depths = device->readTexture(depth, 0);
    REQUIRE(depths.has_value());
    REQUIRE(depths->size() == usize{kTargetSize} * kTargetSize * sizeof(f32));
    u32 wrongDepths = 0;
    for (usize i = 0; i < depths->size(); i += sizeof(f32))
    {
        f32 value = 0.0f;
        std::memcpy(&value, depths->data() + i, sizeof(value));
        wrongDepths += value == 0.75f ? 0u : 1u;
    }
    CHECK(wrongDepths == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: with 4 samples a resolved edge mixes the colors and the depth keeps sample 0")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    // Vulkan requires 1 and 4 samples for these formats as attachments.
    CHECK((device->supportedSampleCounts(Format::Rgba8Unorm) & 5u) == 5u);
    CHECK((device->supportedSampleCounts(Format::D32Float) & 5u) == 5u);

    TextureDesc multisampledDesc;
    multisampledDesc.width = kTargetSize;
    multisampledDesc.height = kTargetSize;
    multisampledDesc.format = Format::Rgba8Unorm;
    multisampledDesc.usage = TextureUsage::ColorAttachment | TextureUsage::Sampled;
    multisampledDesc.debugName = "test: multisampled color";
    multisampledDesc.samples = 4;
    const TextureHandle multisampledColor = device->createTexture(multisampledDesc);
    multisampledDesc.format = Format::D32Float;
    multisampledDesc.usage = TextureUsage::DepthAttachment;
    multisampledDesc.debugName = "test: multisampled depth";
    const TextureHandle multisampledDepth = device->createTexture(multisampledDesc);
    const TextureHandle color =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: resolved color");
    const TextureHandle depth =
        createTexture(*device, Format::D32Float, TextureUsage::DepthAttachment | TextureUsage::CopySource,
                      "test: resolved depth");
    GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = shader;
    pipelineDesc.vertexEntryPoint = "vsRect";
    pipelineDesc.fragmentEntryPoint = "psRect";
    pipelineDesc.colorFormats = {Format::Rgba8Unorm};
    pipelineDesc.depthFormat = Format::D32Float;
    pipelineDesc.depthTest = true;
    pipelineDesc.depthWrite = true;
    pipelineDesc.samples = 4;
    pipelineDesc.debugName = "test: multisampled rectangle";
    const PipelineHandle pipeline = device->createGraphicsPipeline(pipelineDesc);
    REQUIRE(multisampledColor.isValid());
    REQUIRE(multisampledDepth.isValid());
    REQUIRE(color.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(pipeline.isValid());

    // White from the left side to the middle of column 32: its samples at x 0.125 and 0.375 are covered,
    // those at 0.625 and 0.875 are not (Vulkan's standard locations), and sample 0 is at 0.375.
    constexpr u32 kEdgeColumn = kTargetSize / 2;
    RectConstants rect;
    rect.rect = {-1.0f, -1.0f, (static_cast<f32>(kEdgeColumn) + 0.5f) / kTargetSize * 2.0f - 1.0f, 1.0f};
    rect.depth = 0.75f;
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(multisampledColor, TextureState::ColorAttachment);
            commands.transition(multisampledDepth, TextureState::DepthAttachment);
            commands.transition(color, TextureState::ColorAttachment);
            commands.transition(depth, TextureState::DepthAttachment);
            RenderingDesc rendering;
            rendering.colorTargets[0] = ColorTarget{multisampledColor, LoadOp::Clear, kClearColor, color};
            rendering.depthTarget = DepthTarget{multisampledDepth, LoadOp::Clear, 0.0f, depth};
            commands.beginRendering(rendering);
            commands.bindPipeline(pipeline);
            drawRect(commands, rect);
            commands.endRendering();
        }));

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(color, 0);
    REQUIRE(pixels.has_value());
    std::string firstWrong;
    const u32 wrong = countWrongPixels(
        *pixels, [](u32 x, u32) { return x < kEdgeColumn ? Rgba8{255, 255, 255, 255} : Rgba8{0, 0, 0, 255}; },
        firstWrong);
    // Column 32 is half white: the average of its samples, rounded either way.
    u32 halfWhite = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        const Rgba8 pixel = pixelAt(*pixels, kEdgeColumn, y);
        halfWhite += (pixel.r == 127 || pixel.r == 128) && pixel.r == pixel.g && pixel.g == pixel.b ? 1u : 0u;
    }
    CAPTURE(firstWrong);
    CHECK(wrong == kTargetSize); // only column 32 differs from white or black
    CHECK(halfWhite == kTargetSize);

    // The resolved depth is sample 0's, covered in column 32 too.
    const std::optional<std::vector<std::byte>> depths = device->readTexture(depth, 0);
    REQUIRE(depths.has_value());
    REQUIRE(depths->size() == usize{kTargetSize} * kTargetSize * sizeof(f32));
    u32 wrongDepths = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        for (u32 x = 0; x < kTargetSize; ++x)
        {
            f32 value = 0.0f;
            std::memcpy(&value, depths->data() + (usize{y} * kTargetSize + x) * sizeof(f32), sizeof(value));
            wrongDepths += value == (x <= kEdgeColumn ? 0.75f : 0.0f) ? 0u : 1u;
        }
    }
    CHECK(wrongDepths == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: invalid multisampled textures fail with a message")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    TextureDesc valid;
    valid.width = kTargetSize;
    valid.height = kTargetSize;
    valid.format = Format::Rgba8Unorm;
    valid.usage = TextureUsage::ColorAttachment | TextureUsage::Sampled;
    valid.debugName = "test: multisampled";
    valid.samples = 4;
    {
        const ExpectedErrors expectedErrors;
        TextureDesc desc = valid;
        desc.samples = 3;
        CHECK_FALSE(device->createTexture(desc).isValid());

        desc = valid;
        desc.usage = TextureUsage::Sampled; // never drawn into
        CHECK_FALSE(device->createTexture(desc).isValid());

        desc = valid;
        desc.usage = TextureUsage::ColorAttachment | TextureUsage::Storage;
        CHECK_FALSE(device->createTexture(desc).isValid());

        desc = valid;
        desc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
        CHECK_FALSE(device->createTexture(desc).isValid());

        desc = valid;
        desc.samples = 16;
        CHECK_FALSE(device->createTexture(desc).isValid());
    }
    const TextureHandle texture = device->createTexture(valid);
    CHECK(texture.isValid());
    device->destroyTexture(texture);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: setDepthBias moves the depth that a pipeline with depthBias writes")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle color =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment, "test: color target");
    const TextureHandle depth =
        createTexture(*device, Format::D32Float, TextureUsage::DepthAttachment | TextureUsage::CopySource,
                      "test: depth target");
    const PipelineHandle plain =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, true);
    const PipelineHandle biased = createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back,
                                                     true, BlendMode::Opaque, true);
    REQUIRE(color.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(plain.isValid());
    REQUIRE(biased.isValid());

    // The same depth, 0.5, on both halves: the left one moved away from the camera by 1000 steps of the
    // format, the right one not, although it is drawn after the bias is set.
    RectConstants left;
    left.color = {1.0f, 1.0f, 1.0f, 1.0f};
    left.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
    left.depth = 0.5f;
    RectConstants right = left;
    right.rect = {0.0f, -1.0f, 1.0f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(color, TextureState::ColorAttachment);
            commands.transition(depth, TextureState::DepthAttachment);
            beginRendering(commands, color, depth);
            commands.bindPipeline(biased);
            commands.setDepthBias(-1000.0f, 0.0f);
            drawRect(commands, left);
            commands.bindPipeline(plain);
            drawRect(commands, right);
            commands.endRendering();
        }));

    const std::optional<std::vector<std::byte>> depths = device->readTexture(depth, 0);
    REQUIRE(depths.has_value());
    REQUIRE(depths->size() == usize{kTargetSize} * kTargetSize * sizeof(f32));
    const auto depthAt = [&depths](u32 x, u32 y)
    {
        f32 value = 0.0f;
        std::memcpy(&value, depths->data() + (usize{y} * kTargetSize + x) * sizeof(f32), sizeof(value));
        return value;
    };
    // Near 0.5 a step of a 32-bit float is 2^-24: 1000 of them are about 6e-5.
    for (const u32 y : {0u, kTargetSize / 2, kTargetSize - 1})
    {
        CAPTURE(y);
        const f32 biasedDepth = depthAt(kTargetSize / 4, y);
        CHECK(biasedDepth < 0.5f - 3e-5f);
        CHECK(biasedDepth > 0.5f - 2e-4f);
        CHECK(depthAt(kTargetSize * 3 / 4, y) == 0.5f);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: the shadow sampler gives the fraction of texels that a depth is as near as")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> rectShader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    const std::vector<std::byte> compareShader = readShader(KAY_TEST_SHADER_DIR, "shadow_compare_test.spv");
    REQUIRE_FALSE(rectShader.empty());
    REQUIRE_FALSE(compareShader.empty());
    const TextureHandle unused = createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment,
                                               "test: color of the depth drawing");
    const TextureHandle depth = createTexture(
        *device, Format::D32Float, TextureUsage::DepthAttachment | TextureUsage::Sampled, "test: depth");
    const TextureHandle result =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: comparisons");
    const PipelineHandle rectPipeline =
        createRectPipeline(*device, rectShader, Format::Rgba8Unorm, CullMode::Back, true);
    GraphicsPipelineDesc compareDesc;
    compareDesc.shader = compareShader;
    compareDesc.vertexEntryPoint = "vsFullscreen";
    compareDesc.fragmentEntryPoint = "psCompare";
    compareDesc.colorFormats = {Format::Rgba8Unorm};
    compareDesc.cullMode = CullMode::None;
    compareDesc.debugName = "test: compare";
    const PipelineHandle comparePipeline = device->createGraphicsPipeline(compareDesc);
    REQUIRE(unused.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(result.isValid());
    REQUIRE(rectPipeline.isValid());
    REQUIRE(comparePipeline.isValid());

    // The depth texture: 0.25 on the left half, 0.75 on the right one (nearer with reversed Z).
    RectConstants rightHalf;
    rightHalf.color = {1.0f, 1.0f, 1.0f, 1.0f};
    rightHalf.rect = {0.0f, -1.0f, 1.0f, 1.0f};
    rightHalf.depth = 0.75f;
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(unused, TextureState::ColorAttachment);
            commands.transition(depth, TextureState::DepthAttachment);
            RenderingDesc rendering;
            rendering.colorTargets[0] = ColorTarget{unused, LoadOp::Clear, kClearColor, {}};
            rendering.depthTarget = DepthTarget{depth, LoadOp::Clear, 0.25f, {}};
            commands.beginRendering(rendering);
            commands.bindPipeline(rectPipeline);
            drawRect(commands, rightHalf);
            commands.endRendering();
            commands.transition(depth, TextureState::ShaderRead);
        }));

    struct Case
    {
        const char* name;
        f32 depth;
        f32 offset; // in texels, along x
        // The red expected in column x, the same on every row.
        u8 (*expected)(u32 x);
    };
    constexpr u32 kHalf = kTargetSize / 2;
    const std::array<Case, 5> cases = {{
        {"between the two depths: only the far half passes", 0.5f, 0.0f,
         [](u32 x) -> u8 { return x < kHalf ? 255 : 0; }},
        {"nearer than both: everything passes", 0.8f, 0.0f, [](u32) -> u8 { return 255; }},
        {"farther than both: nothing passes", 0.1f, 0.0f, [](u32) -> u8 { return 0; }},
        // Halfway between two texels each sample weighs both: half of it passes where they differ, also in
        // the last column, whose right texel is outside the texture, at the far plane.
        {"half a texel to the right: bilinear weights", 0.5f, 0.5f,
         [](u32 x) -> u8 { return x == kHalf - 1 || x == kTargetSize - 1 ? 128 : (x < kHalf ? 255 : 0); }},
        {"outside the texture: the far plane, which every depth passes", 0.1f, f32{kTargetSize},
         [](u32) -> u8 { return 255; }},
    }};
    for (const Case& testCase : cases)
    {
        CAPTURE(testCase.name);
        CompareConstants constants;
        constants.texture = device->textureIndex(depth);
        constants.depth = testCase.depth;
        constants.offset = {testCase.offset / f32{kTargetSize}, 0.0f};
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(result, TextureState::ColorAttachment);
                beginRendering(commands, result);
                commands.bindPipeline(comparePipeline);
                commands.pushConstants(constants);
                commands.draw(3);
                commands.endRendering();
            }));
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(result, 0);
        REQUIRE(pixels.has_value());
        // Within one step of 8 bits: half of the weight can round either way.
        u32 wrong = 0;
        std::string firstWrong;
        for (u32 y = 0; y < kTargetSize; ++y)
        {
            for (u32 x = 0; x < kTargetSize; ++x)
            {
                if (!near(pixelAt(*pixels, x, y), Rgba8{testCase.expected(x), 0, 0, 255}) && wrong++ == 0)
                {
                    firstWrong = std::to_string(x) + "," + std::to_string(y);
                }
            }
        }
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: alpha blending mixes a translucent color with the one below")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const PipelineHandle opaque =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, false);
    const PipelineHandle blended =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, false, BlendMode::Alpha);
    REQUIRE(target.isValid());
    REQUIRE(opaque.isValid());
    REQUIRE(blended.isValid());

    // An opaque color everywhere, then red at 40% over the left half.
    RectConstants below;
    below.color = {0.2f, 0.4f, 0.6f, 1.0f};
    RectConstants above;
    above.color = {1.0f, 0.0f, 0.0f, 0.4f};
    above.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(target, TextureState::ColorAttachment);
            beginRendering(commands, target);
            commands.bindPipeline(opaque);
            drawRect(commands, below);
            commands.bindPipeline(blended);
            drawRect(commands, above);
            commands.endRendering();
        }));

    // Color: red * 0.4 + below * 0.6 = (0.52, 0.24, 0.36). Alpha: 0.4 + 1 * 0.6 = 1. The GPU may round the
    // 8-bit result either way.
    const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
    REQUIRE(pixels.has_value());
    const auto near = [](Rgba8 actual, Rgba8 expected)
    {
        const auto close = [](u8 a, u8 b)
        {
            return a + 1 >= b && b + 1 >= a;
        };
        return close(actual.r, expected.r) && close(actual.g, expected.g) && close(actual.b, expected.b) &&
               close(actual.a, expected.a);
    };
    const Rgba8 mixed{133, 61, 92, 255};
    const Rgba8 untouched{51, 102, 153, 255};
    u32 wrong = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        for (u32 x = 0; x < kTargetSize; ++x)
        {
            wrong += near(pixelAt(*pixels, x, y), x < kTargetSize / 2 ? mixed : untouched) ? 0u : 1u;
        }
    }
    CAPTURE(pixelAt(*pixels, 0, 0));
    CAPTURE(pixelAt(*pixels, kTargetSize - 1, 0));
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: premultiplied blending adds a color to what it leaves of the one below")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba16Float, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: float color target");
    const PipelineHandle opaque =
        createRectPipeline(*device, shader, Format::Rgba16Float, CullMode::Back, false);
    const PipelineHandle blended = createRectPipeline(*device, shader, Format::Rgba16Float, CullMode::Back,
                                                      false, BlendMode::Premultiplied);
    REQUIRE(target.isValid());
    REQUIRE(opaque.isValid());
    REQUIRE(blended.isValid());

    // Over the left half a color of alpha 0.25, already multiplied by it; over the right one a light, which
    // hides nothing.
    RectConstants below;
    below.color = {0.2f, 0.4f, 0.6f, 0.5f};
    RectConstants glass;
    glass.color = {0.25f, 0.0f, 0.125f, 0.25f};
    glass.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
    RectConstants light;
    light.color = {1.0f, 2.0f, 3.0f, 0.0f};
    light.rect = {0.0f, -1.0f, 1.0f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(target, TextureState::ColorAttachment);
            beginRendering(commands, target);
            commands.bindPipeline(opaque);
            drawRect(commands, below);
            commands.bindPipeline(blended);
            drawRect(commands, glass);
            drawRect(commands, light);
            commands.endRendering();
        }));

    // new + old * (1 - newAlpha), alpha included.
    const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kTargetSize} * kTargetSize * 4 * sizeof(u16));
    constexpr std::array<f32, 4> kLeft = {0.4f, 0.3f, 0.575f, 0.625f};
    constexpr std::array<f32, 4> kRight = {1.2f, 2.4f, 3.6f, 0.5f};
    u32 wrong = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        for (u32 x = 0; x < kTargetSize; ++x)
        {
            std::array<u16, 4> halves{};
            std::memcpy(halves.data(), pixels->data() + (usize{y} * kTargetSize + x) * sizeof(halves),
                        sizeof(halves));
            const std::array<f32, 4>& expected = x < kTargetSize / 2 ? kLeft : kRight;
            for (usize channel = 0; channel < 4; ++channel)
            {
                const f32 value = kay::math::halfToFloat(halves[channel]);
                wrong += std::abs(value - expected[channel]) <= 0.003f ? 0u : 1u;
            }
        }
    }
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: additive blending sums colors, beyond 1 on a float target")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba16Float, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: float color target");
    const PipelineHandle opaque =
        createRectPipeline(*device, shader, Format::Rgba16Float, CullMode::Back, false);
    const PipelineHandle added =
        createRectPipeline(*device, shader, Format::Rgba16Float, CullMode::Back, false, BlendMode::Additive);
    REQUIRE(target.isValid());
    REQUIRE(opaque.isValid());
    REQUIRE(added.isValid());

    // An opaque color everywhere, then another one added twice over the left half.
    RectConstants below;
    below.color = {0.2f, 0.4f, 0.6f, 1.0f};
    RectConstants above;
    above.color = {0.5f, 0.25f, 0.75f, 0.5f};
    above.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(target, TextureState::ColorAttachment);
            beginRendering(commands, target);
            commands.bindPipeline(opaque);
            drawRect(commands, below);
            commands.bindPipeline(added);
            drawRect(commands, above);
            drawRect(commands, above);
            commands.endRendering();
        }));

    // Left: below + 2 * above = (1.2, 0.9, 2.1, 2), alpha included. Right: below alone. Half floats hold
    // these values within a thousandth.
    const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kTargetSize} * kTargetSize * 4 * sizeof(u16));
    constexpr std::array<f32, 4> kSum = {1.2f, 0.9f, 2.1f, 2.0f};
    u32 wrong = 0;
    for (u32 y = 0; y < kTargetSize; ++y)
    {
        for (u32 x = 0; x < kTargetSize; ++x)
        {
            std::array<u16, 4> halves{};
            std::memcpy(halves.data(), pixels->data() + (usize{y} * kTargetSize + x) * sizeof(halves),
                        sizeof(halves));
            const std::array<f32, 4>& expected = x < kTargetSize / 2 ? kSum : below.color;
            for (usize channel = 0; channel < 4; ++channel)
            {
                const f32 value = kay::math::halfToFloat(halves[channel]);
                wrong += std::abs(value - expected[channel]) <= 0.002f ? 0u : 1u;
            }
        }
    }
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a pipeline leaves the color targets it keeps as they are")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureUsage usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
    const TextureHandle written = createTexture(*device, Format::Rgba8Unorm, usage, "test: written target");
    const TextureHandle kept = createTexture(*device, Format::Rgba8Unorm, usage, "test: kept target");
    // The fragment shader writes only its first target; the pipeline keeps the second.
    GraphicsPipelineDesc desc;
    desc.shader = shader;
    desc.vertexEntryPoint = "vsRect";
    desc.fragmentEntryPoint = "psRect";
    desc.colorFormats = {Format::Rgba8Unorm, Format::Rgba8Unorm};
    desc.keptColorTargets = 1u << 1;
    desc.debugName = "test: rectangle that keeps its second target";
    const PipelineHandle pipeline = device->createGraphicsPipeline(desc);
    REQUIRE(written.isValid());
    REQUIRE(kept.isValid());
    REQUIRE(pipeline.isValid());

    RectConstants rect;
    rect.color = {1.0f, 0.0f, 0.0f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(written, TextureState::ColorAttachment);
            commands.transition(kept, TextureState::ColorAttachment);
            RenderingDesc rendering;
            rendering.colorTargets[0] = ColorTarget{written, LoadOp::Clear, kClearColor, {}};
            rendering.colorTargets[1] = ColorTarget{kept, LoadOp::Clear, {0.0f, 0.0f, 1.0f, 1.0f}, {}};
            commands.beginRendering(rendering);
            commands.bindPipeline(pipeline);
            drawRect(commands, rect);
            commands.endRendering();
        }));

    // The rectangle covers both targets: red in the first, the clear color still in the second.
    for (const auto& [texture, expected] : {std::pair{written, std::array<u8, 4>{255, 0, 0, 255}},
                                            std::pair{kept, std::array<u8, 4>{0, 0, 255, 255}}})
    {
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(texture, 0);
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == usize{kTargetSize} * kTargetSize * 4);
        u32 wrong = 0;
        for (usize pixel = 0; pixel < usize{kTargetSize} * kTargetSize; ++pixel)
        {
            for (usize channel = 0; channel < 4; ++channel)
            {
                wrong += static_cast<u8>((*pixels)[pixel * 4 + channel]) == expected[channel] ? 0u : 1u;
            }
        }
        CHECK(wrong == 0u);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: setScissor limits the pixels a draw touches, clipped to the targets")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const PipelineHandle pipeline =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::Back, false);
    REQUIRE(target.isValid());
    REQUIRE(pipeline.isValid());

    // A rectangle over the whole target, drawn through a scissor; pixels outside the scissor keep the clear
    // color. Returns the pixels that changed, as a count, and checks that they are the expected ones.
    struct Scissor
    {
        u32 x;
        u32 y;
        u32 width;
        u32 height;
    };
    const auto drawThrough = [&](Scissor scissor, Scissor expected)
    {
        RectConstants rect;
        rect.color = {1.0f, 1.0f, 1.0f, 1.0f};
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                beginRendering(commands, target);
                commands.bindPipeline(pipeline);
                commands.setScissor(scissor.x, scissor.y, scissor.width, scissor.height);
                drawRect(commands, rect);
                commands.endRendering();
            }));
        const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
        std::string firstWrong;
        const u32 wrong = countWrongPixels(
            *pixels,
            [&expected](u32 x, u32 y)
            {
                const bool drawn = x >= expected.x && x < expected.x + expected.width && y >= expected.y &&
                                   y < expected.y + expected.height;
                return drawn ? Rgba8{255, 255, 255, 255} : Rgba8{0, 0, 0, 255};
            },
            firstWrong);
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    };

    SUBCASE("inside the target, from the top-left corner")
    {
        drawThrough({8, 16, 24, 32}, {8, 16, 24, 32});
    }
    SUBCASE("partly outside: clipped")
    {
        drawThrough({48, 40, 100, 1000}, {48, 40, kTargetSize - 48, kTargetSize - 40});
    }
    SUBCASE("empty, or entirely outside: nothing is drawn")
    {
        drawThrough({10, 10, 0, 5}, {0, 0, 0, 0});
        drawThrough({200, 300, 10, 10}, {0, 0, 0, 0});
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: barriers move textures together, and textureState follows them")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle color = createTexture(
        *device, Format::Rgba8Unorm,
        TextureUsage::ColorAttachment | TextureUsage::Sampled | TextureUsage::CopySource, "test: color");
    const TextureHandle storage = createTexture(
        *device, Format::Rgba16Float, TextureUsage::Storage | TextureUsage::Sampled, "test: storage");
    const PipelineHandle pipeline =
        createRectPipeline(*device, shader, Format::Rgba8Unorm, CullMode::None, false);
    const TextureHandle scratch =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment, "test: destroyed inside");
    REQUIRE(color.isValid());
    REQUIRE(storage.isValid());
    REQUIRE(pipeline.isValid());
    REQUIRE(scratch.isValid());

    RectConstants rect; // the whole target
    rect.color = {0.2f, 0.4f, 0.6f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            CHECK_FALSE(commands.textureState(color).has_value());
            CHECK_FALSE(commands.textureState(storage).has_value());
            // Debug labels work in submitImmediate too; timers record nothing there.
            commands.beginDebugLabel("test: draw");
            commands.beginTimer("test: not timed");
            const std::array<TextureBarrier, 2> toWrite = {
                TextureBarrier{color, TextureState::ColorAttachment, true},
                TextureBarrier{storage, TextureState::Storage, true}};
            commands.barriers(toWrite);
            CHECK(commands.textureState(color) == TextureState::ColorAttachment);
            CHECK(commands.textureState(storage) == TextureState::Storage);
            RenderingDesc rendering;
            rendering.colorTargets[0] = ColorTarget{color, LoadOp::DontCare, kClearColor, {}};
            commands.beginRendering(rendering);
            commands.bindPipeline(pipeline);
            drawRect(commands, rect);
            commands.endRendering();
            commands.endTimer();
            commands.endDebugLabel();
            // Without discard the barrier keeps the pixels just drawn.
            const std::array<TextureBarrier, 2> toRead = {TextureBarrier{color, TextureState::ShaderRead},
                                                          TextureBarrier{storage, TextureState::ShaderRead}};
            commands.barriers(toRead);
            CHECK(commands.textureState(color) == TextureState::ShaderRead);
            CHECK(commands.textureState(storage) == TextureState::ShaderRead);

            // A texture destroyed here is still used by the commands above: it goes once they have run.
            commands.transition(scratch, TextureState::ColorAttachment);
            device->destroyTexture(scratch);
            CHECK_FALSE(device->isAlive(scratch));
        }));

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(color, 0);
    REQUIRE(pixels.has_value());
    std::string first;
    CHECK(countWrongPixels(*pixels, [](u32, u32) { return Rgba8{51, 102, 153, 255}; }, first) == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a compute shader fills a storage texture through the bindless set")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle storage = createTexture(
        *device, Format::Rgba16Float, TextureUsage::Storage | TextureUsage::CopySource, "test: storage");
    ComputePipelineDesc desc;
    desc.shader = shader;
    desc.entryPoint = "csFill";
    desc.debugName = "test: fill";
    const PipelineHandle pipeline = device->createComputePipeline(desc);
    REQUIRE(storage.isValid());
    REQUIRE(pipeline.isValid());

    RectConstants constants;
    constants.color = {0.25f, 0.5f, 0.75f, 1.0f};
    constants.storageTexture = device->textureIndex(storage);
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(storage, TextureState::Storage);
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch(kTargetSize / 8, kTargetSize / 8);
        }));

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(storage, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kTargetSize} * kTargetSize * 4 * sizeof(u16));
    // 0.25, 0.5, 0.75 and 1 as half-precision floats.
    constexpr std::array<u16, 4> kExpected = {0x3400, 0x3800, 0x3A00, 0x3C00};
    u32 wrongPixels = 0;
    for (usize offset = 0; offset < pixels->size(); offset += sizeof(kExpected))
    {
        std::array<u16, 4> texel{};
        std::memcpy(texel.data(), pixels->data() + offset, sizeof(texel));
        wrongPixels += texel == kExpected ? 0u : 1u;
    }
    CHECK(wrongPixels == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a draw uses the indices that a compute shader wrote")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> drawShader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    const std::vector<std::byte> bufferShader = readShader(KAY_TEST_SHADER_DIR, "buffer_test.spv");
    REQUIRE_FALSE(drawShader.empty());
    REQUIRE_FALSE(bufferShader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const PipelineHandle rectPipeline =
        createRectPipeline(*device, drawShader, Format::Rgba8Unorm, CullMode::Back, false);
    ComputePipelineDesc computeDesc;
    computeDesc.shader = bufferShader;
    computeDesc.entryPoint = "csStep";
    computeDesc.debugName = "test: step";
    const PipelineHandle stepPipeline = device->createComputePipeline(computeDesc);
    // The six vertices of the rectangle, from a buffer of zeros: index i is 3 × 0 + i.
    constexpr u32 kIndexCount = 6;
    BufferDesc bufferDesc;
    bufferDesc.size = kIndexCount * sizeof(u32);
    bufferDesc.debugName = "test: zeros";
    const BufferHandle zeros = device->createBuffer(bufferDesc);
    bufferDesc.indexData = true;
    bufferDesc.debugName = "test: written indices";
    const BufferHandle indices = device->createBuffer(bufferDesc);
    REQUIRE(target.isValid());
    REQUIRE(rectPipeline.isValid());
    REQUIRE(stepPipeline.isValid());
    REQUIRE(zeros.isValid());
    REQUIRE(indices.isValid());
    const std::array<std::byte, kIndexCount * sizeof(u32)> noBytes{};
    REQUIRE(device->uploadBuffer(zeros, 0, noBytes));
    REQUIRE(device->uploadBuffer(indices, 0, noBytes)); // without the dispatch the triangles are empty

    StepConstants step;
    step.source = device->bufferAddress(zeros);
    step.destination = device->bufferAddress(indices);
    step.count = kIndexCount;
    RectConstants rect;
    rect.color = {1.0f, 0.2f, 0.6f, 1.0f};
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.bindPipeline(stepPipeline);
            commands.pushConstants(step);
            commands.dispatch(1);
            commands.bufferBarriers(std::array{indices});
            commands.transition(target, TextureState::ColorAttachment);
            beginRendering(commands, target);
            commands.bindPipeline(rectPipeline);
            commands.bindIndexBuffer(indices, kay::rhi::IndexType::U32);
            commands.pushConstants(rect);
            commands.drawIndexed(kIndexCount);
            commands.endRendering();
        }));
    const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
    REQUIRE(pixels.has_value());
    std::string firstWrong;
    const u32 wrong =
        countWrongPixels(*pixels, [](u32, u32) { return Rgba8{255, 51, 153, 255}; }, firstWrong);
    CAPTURE(firstWrong);
    CHECK(wrong == 0u);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: the cube of mesh_test.slang covers the center of the image but not the corners")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "mesh_test.spv");
    REQUIRE_FALSE(shader.empty());

    // The cube's vertices and indices, as the sandbox loads them.
    const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);
    BufferDesc vertexDesc;
    vertexDesc.size = cube.vertices.size() * sizeof(kay::assets::MeshVertex);
    vertexDesc.debugName = "test: cube vertices";
    const BufferHandle vertices = device->createBuffer(vertexDesc);
    BufferDesc indexDesc;
    indexDesc.size = cube.indices.size() * sizeof(u16);
    indexDesc.indexData = true;
    indexDesc.debugName = "test: cube indices";
    const BufferHandle indices = device->createBuffer(indexDesc);
    REQUIRE(vertices.isValid());
    REQUIRE(indices.isValid());
    REQUIRE(device->uploadBuffer(vertices, 0, std::as_bytes(std::span(cube.vertices))));
    REQUIRE(device->uploadBuffer(indices, 0, std::as_bytes(std::span(cube.indices))));

    // A white texture: the shader's light alone shades the faces.
    TextureDesc albedoDesc;
    albedoDesc.width = 1;
    albedoDesc.height = 1;
    albedoDesc.debugName = "test: white";
    const TextureHandle albedo = device->createTexture(albedoDesc);
    REQUIRE(albedo.isValid());
    const std::array<std::byte, 4> white = {std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};
    REQUIRE(device->uploadTexture(albedo, 0, white));

    const TextureHandle color =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    const TextureHandle depth =
        createTexture(*device, Format::D32Float, TextureUsage::DepthAttachment, "test: depth target");
    GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = shader;
    pipelineDesc.colorFormats = {Format::Rgba8Unorm};
    pipelineDesc.depthFormat = Format::D32Float;
    pipelineDesc.depthTest = true;
    pipelineDesc.depthWrite = true;
    pipelineDesc.debugName = "test: mesh";
    const PipelineHandle pipeline = device->createGraphicsPipeline(pipelineDesc);
    REQUIRE(color.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(pipeline.isValid());

    // Camera 3 m in front of the cube, looking at it along -Z: a 60 degree vertical field of view and a
    // reversed-Z projection with the far plane at infinity, near plane 0.1 m. Column-major.
    const f32 focal = 1.0f / std::tan(0.5f * 1.0471976f);
    constexpr f32 kNear = 0.1f;
    MeshConstants constants;
    constants.clipFromObject = {focal, 0.0f,  0.0f,  0.0f,  //
                                0.0f,  focal, 0.0f,  0.0f,  //
                                0.0f,  0.0f,  0.0f,  -1.0f, //
                                0.0f,  0.0f,  kNear, 3.0f};
    constants.vertices = device->bufferAddress(vertices);
    constants.albedoTexture = device->textureIndex(albedo);

    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(color, TextureState::ColorAttachment);
            commands.transition(depth, TextureState::DepthAttachment);
            beginRendering(commands, color, depth);
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.bindIndexBuffer(indices);
            commands.drawIndexed(static_cast<u32>(cube.indices.size()));
            commands.endRendering();
        }));

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(color, 0);
    REQUIRE(pixels.has_value());
    // The front face fills the center, lit and grey: white albedo times the light.
    const Rgba8 center = pixelAt(*pixels, kTargetSize / 2, kTargetSize / 2);
    CAPTURE(center);
    CHECK(center.r == center.g);
    CHECK(center.g == center.b);
    CHECK(center.r > 0);
    CHECK(center.a == 255);
    const Rgba8 clearColor{0, 0, 0, 255};
    CHECK(pixelAt(*pixels, 0, 0) == clearColor);
    CHECK(pixelAt(*pixels, kTargetSize - 1, 0) == clearColor);
    CHECK(pixelAt(*pixels, 0, kTargetSize - 1) == clearColor);
    CHECK(pixelAt(*pixels, kTargetSize - 1, kTargetSize - 1) == clearColor);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a full-screen triangle copies a texture onto the target, the right way up")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "fullscreen_test.spv");
    REQUIRE_FALSE(shader.empty());
    const TextureHandle target =
        createTexture(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource,
                      "test: color target");
    GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = shader;
    pipelineDesc.colorFormats = {Format::Rgba8Unorm};
    pipelineDesc.cullMode = CullMode::None;
    pipelineDesc.debugName = "test: full screen";
    const PipelineHandle pipeline = device->createGraphicsPipeline(pipelineDesc);
    REQUIRE(target.isValid());
    REQUIRE(pipeline.isValid());

    // Copies `source` onto the target and reads the target back.
    const auto copy = [&](TextureHandle source)
    {
        const FullscreenConstants constants{device->textureIndex(source)};
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(target, TextureState::ColorAttachment);
                beginRendering(commands, target);
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
                commands.endRendering();
            }));
        std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
        REQUIRE(pixels.has_value());
        return std::move(*pixels);
    };
    const auto createSource = [&](u32 size, const char* name)
    {
        TextureDesc desc;
        desc.width = size;
        desc.height = size;
        desc.format = Format::Rgba8Unorm;
        desc.usage = TextureUsage::Sampled;
        desc.debugName = name;
        return device->createTexture(desc);
    };

    SUBCASE("at the same size every pixel gets its own texel")
    {
        // Every texel different: red grows to the right, green downwards.
        const auto texel = [](u32 x, u32 y)
        {
            return Rgba8{static_cast<u8>(4 * x), static_cast<u8>(4 * y), 128, 255};
        };
        const TextureHandle source = createSource(kTargetSize, "test: gradient");
        REQUIRE(source.isValid());
        REQUIRE(device->uploadTexture(source, 0, makeTexels(kTargetSize, kTargetSize, texel)));
        const std::vector<std::byte> pixels = copy(source);
        u32 wrong = 0;
        std::string firstWrong;
        for (u32 y = 0; y < kTargetSize; ++y)
        {
            for (u32 x = 0; x < kTargetSize; ++x)
            {
                if (!near(pixelAt(pixels, x, y), texel(x, y)) && wrong++ == 0)
                {
                    firstWrong = std::to_string(x) + "," + std::to_string(y);
                }
            }
        }
        CAPTURE(firstWrong);
        CHECK(wrong == 0u);
    }

    SUBCASE("a smaller texture is stretched over the target, its first row at the top")
    {
        // 2 x 2 texels, one per quadrant; near the corners of the target the filter reads only the texel of
        // that corner.
        const std::array<Rgba8, 4> corners = {Rgba8{255, 0, 0, 255}, Rgba8{0, 255, 0, 255},
                                              Rgba8{0, 0, 255, 255}, Rgba8{255, 255, 255, 255}};
        const TextureHandle source = createSource(2, "test: quadrants");
        REQUIRE(source.isValid());
        REQUIRE(device->uploadTexture(
            source, 0, makeTexels(2, 2, [&corners](u32 x, u32 y) { return corners[2 * y + x]; })));
        const std::vector<std::byte> pixels = copy(source);
        constexpr u32 kNear = 4;
        constexpr u32 kFar = kTargetSize - 1 - kNear;
        CHECK(pixelAt(pixels, kNear, kNear) == corners[0]);
        CHECK(pixelAt(pixels, kFar, kNear) == corners[1]);
        CHECK(pixelAt(pixels, kNear, kFar) == corners[2]);
        CHECK(pixelAt(pixels, kFar, kFar) == corners[3]);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: setAnisotropy changes the anisotropy of the surface sampler")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const u32 maxAnisotropy = device->maxAnisotropy();
    CAPTURE(maxAnisotropy);
    REQUIRE(maxAnisotropy >= 1u);
    // DeviceDesc::anisotropy is 8, lowered to the GPU's limit.
    CHECK(device->anisotropy() == std::min(8u, maxAnisotropy));

    SUBCASE("the value is kept between 1 and the GPU's limit")
    {
        device->setAnisotropy(0);
        CHECK(device->anisotropy() == 1u);
        device->setAnisotropy(1000);
        CHECK(device->anisotropy() == maxAnisotropy);
        device->setAnisotropy(2);
        CHECK(device->anisotropy() == std::min(2u, maxAnisotropy));
    }

    SUBCASE("stripes seen at a grazing angle stay sharp with anisotropy 16 and turn grey without")
    {
        // Every GPU KayEngine targets allows 16.
        REQUIRE(maxAnisotropy >= 16u);
        const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "sampling_test.spv");
        REQUIRE_FALSE(shader.empty());
        GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = shader;
        pipelineDesc.vertexEntryPoint = "vsFullscreen";
        pipelineDesc.fragmentEntryPoint = "psStretched";
        pipelineDesc.colorFormats = {Format::Rgba8Unorm};
        pipelineDesc.cullMode = CullMode::None;
        pipelineDesc.debugName = "test: stretched";
        const PipelineHandle pipeline = device->createGraphicsPipeline(pipelineDesc);
        const TextureHandle target =
            createTexture(*device, Format::Rgba8Unorm,
                          TextureUsage::ColorAttachment | TextureUsage::CopySource, "test: color target");
        REQUIRE(pipeline.isValid());
        REQUIRE(target.isValid());

        // Level 0 has vertical stripes one texel wide, black and white; the smaller levels are their average,
        // a uniform grey. A pixel covers one texel across and 16 down: without anisotropy the GPU samples the
        // level where 16 texels make one, all grey; with 16 it takes 16 samples down a column of level 0.
        TextureDesc stripesDesc;
        stripesDesc.width = kTargetSize;
        stripesDesc.height = kTargetSize;
        stripesDesc.mipLevels = 7; // 64 down to 1
        stripesDesc.format = Format::Rgba8Unorm;
        stripesDesc.usage = TextureUsage::Sampled;
        stripesDesc.debugName = "test: stripes";
        const TextureHandle stripes = device->createTexture(stripesDesc);
        REQUIRE(stripes.isValid());
        REQUIRE(device->uploadTexture(stripes, 0,
                                      makeTexels(kTargetSize, kTargetSize,
                                                 [](u32 x, u32)
                                                 {
                                                     const u8 value = x % 2 == 0 ? 0 : 255;
                                                     return Rgba8{value, value, value, 255};
                                                 })));
        for (u32 level = 1; level < stripesDesc.mipLevels; ++level)
        {
            const u32 size = kTargetSize >> level;
            REQUIRE(device->uploadTexture(
                stripes, level, makeTexels(size, size, [](u32, u32) { return Rgba8{128, 128, 128, 255}; })));
        }

        // Mean difference between horizontal neighbours of the image drawn with `anisotropy`: 255 for sharp
        // stripes, 0 for a uniform grey.
        const auto contrast = [&](u32 anisotropy)
        {
            device->setAnisotropy(anisotropy);
            REQUIRE(device->anisotropy() == anisotropy);
            const SamplingConstants constants{device->textureIndex(stripes), 16.0f};
            REQUIRE(device->submitImmediate(
                [&](CommandList& commands)
                {
                    commands.transition(target, TextureState::ColorAttachment);
                    beginRendering(commands, target);
                    commands.bindPipeline(pipeline);
                    commands.pushConstants(constants);
                    commands.draw(3);
                    commands.endRendering();
                }));
            const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
            REQUIRE(pixels.has_value());
            u32 sum = 0;
            for (u32 y = 0; y < kTargetSize; ++y)
            {
                for (u32 x = 0; x + 1 < kTargetSize; ++x)
                {
                    sum += static_cast<u32>(
                        std::abs(int{pixelAt(*pixels, x, y).r} - int{pixelAt(*pixels, x + 1, y).r}));
                }
            }
            return static_cast<f32>(sum) / static_cast<f32>(kTargetSize * (kTargetSize - 1));
        };

        const f32 sharp = contrast(16);
        const f32 blurred = contrast(1);
        // Back to 16: the first sampler was replaced, and so is the second.
        const f32 sharpAgain = contrast(16);
        MESSAGE("contrast with anisotropy 16: " << sharp << ", without: " << blurred);
        CHECK(sharp > 128.0f);
        CHECK(blurred < 32.0f);
        CHECK(sharpAgain == doctest::Approx(sharp));
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: invalid pipeline requests fail with a message")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());

    GraphicsPipelineDesc valid;
    valid.shader = shader;
    valid.vertexEntryPoint = "vsRect";
    valid.fragmentEntryPoint = "psRect";
    valid.colorFormats = {Format::Rgba8Unorm};
    valid.debugName = "test: valid";
    {
        const ExpectedErrors expectedErrors;
        const std::array<std::byte, 8> notSpirv{};
        GraphicsPipelineDesc desc = valid;
        desc.shader = notSpirv;
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.vertexEntryPoint = "vsMissing";
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        // psRect exists, but as a fragment shader.
        desc = valid;
        desc.vertexEntryPoint = "psRect";
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.colorFormats.clear();
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.colorFormats = {Format::D32Float};
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.depthTest = true;
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.colorFormats.assign(kay::rhi::kMaxColorTargets + 1, Format::Rgba8Unorm);
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        desc = valid;
        desc.samples = 3;
        CHECK_FALSE(device->createGraphicsPipeline(desc).isValid());

        ComputePipelineDesc compute;
        compute.shader = shader;
        compute.entryPoint = "csMissing";
        CHECK_FALSE(device->createComputePipeline(compute).isValid());
    }

    // The valid description works, and a destroyed pipeline's handle is stale at once.
    const PipelineHandle pipeline = device->createGraphicsPipeline(valid);
    REQUIRE(pipeline.isValid());
    device->destroyPipeline(pipeline);
    CHECK_FALSE(device->isAlive(pipeline));
    device->destroyPipeline(pipeline); // ignored
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: the pipeline cache is saved and one from another GPU is ignored")
{
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());
    // A folder of its own: ctest runs the suite on two GPUs, and other builds may run it at the same time.
    const ScratchDirectory scratch("kay-pipeline-cache-tests");
    const std::filesystem::path path = scratch.path() / "pipeline-cache.bin";
    std::error_code error;

    // Part of the message logged by Device::create for a cache it cannot use.
    constexpr std::string_view kForeignCacheMessage = "was written by another GPU or driver";
    // Part of the message logged by the Device destructor for a cache the driver returned incomplete.
    constexpr std::string_view kIncompleteCacheMessage = "returned an incomplete pipeline cache";
    const auto createPipeline = [&shader](Device& device)
    {
        return createRectPipeline(device, shader, Format::Rgba8Unorm, CullMode::Back, false).isValid();
    };

    // First run: no file yet; the destructor writes it.
    bool incomplete = false;
    {
        const LogCapture log;
        {
            std::optional<Device> device = createTestDevice(path);
            REQUIRE(device.has_value());
            CHECK(createPipeline(*device));
            checkNoMessages(*device);
        }
        incomplete = log.contains(kIncompleteCacheMessage);
    }
    if (incomplete)
    {
        // Some drivers (llvmpipe of Mesa 26.2.5) return less than the header they announce: nothing is
        // saved. A cache from another GPU is still ignored, and removed on exit.
        MESSAGE("this driver returns an incomplete pipeline cache: it is not saved");
        CHECK_FALSE(std::filesystem::exists(path, error));
        std::vector<std::byte> foreign(32, std::byte{0});
        foreign[0] = std::byte{32}; // headerSize
        foreign[4] = std::byte{1};  // VK_PIPELINE_CACHE_HEADER_VERSION_ONE
        for (usize i = 8; i < 16; ++i)
        {
            foreign[i] = std::byte{0xFF}; // vendor and device ids no GPU has
        }
        REQUIRE(kay::writeBinaryFile(path, foreign));
        {
            const LogCapture log;
            {
                std::optional<Device> device = createTestDevice(path);
                REQUIRE(device.has_value());
                CHECK(createPipeline(*device));
                checkNoMessages(*device);
            }
            CHECK(log.contains(kForeignCacheMessage));
            CHECK(log.contains(kIncompleteCacheMessage));
        }
        CHECK_FALSE(std::filesystem::exists(path, error));
        return;
    }
    const std::optional<std::vector<std::byte>> saved = kay::readBinaryFile(path);
    REQUIRE(saved.has_value());
    // At least the 32-byte header: some drivers, like llvmpipe in older Mesa versions, keep nothing else in
    // it.
    CHECK(saved->size() >= 32u);

    // Second run: the file is read back without complaints.
    {
        const LogCapture log;
        std::optional<Device> device = createTestDevice(path);
        REQUIRE(device.has_value());
        CHECK(createPipeline(*device));
        CHECK_FALSE(log.contains(kForeignCacheMessage));
        checkNoMessages(*device);
    }

    // A cache written by another GPU, here a header with another device id, is ignored with a message and
    // replaced on exit.
    std::vector<std::byte> foreign = *saved;
    foreign[12] ^= std::byte{0xFF};
    REQUIRE(kay::writeBinaryFile(path, foreign));
    {
        const LogCapture log;
        std::optional<Device> device = createTestDevice(path);
        REQUIRE(device.has_value());
        CHECK(log.contains(kForeignCacheMessage));
        CHECK(createPipeline(*device));
        checkNoMessages(*device);
    }
    const std::optional<std::vector<std::byte>> replaced = kay::readBinaryFile(path);
    REQUIRE(replaced.has_value());
    REQUIRE(replaced->size() > 16u);
    CHECK(std::memcmp(replaced->data(), saved->data(), 16) == 0); // the right device id again
}

TEST_CASE("rhi::CommandList: frames draw into the backbuffer with a depth target")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    REQUIRE(device.backbufferFormat() != Format::Undefined);
    const std::vector<std::byte> shader = readShader(KAY_TEST_SHADER_DIR, "draw_test.spv");
    REQUIRE_FALSE(shader.empty());

    GraphicsPipelineDesc desc;
    desc.shader = shader;
    desc.vertexEntryPoint = "vsRect";
    desc.fragmentEntryPoint = "psRect";
    desc.colorFormats = {device.backbufferFormat()};
    desc.depthFormat = Format::D32Float;
    desc.depthTest = true;
    desc.depthWrite = true;
    desc.debugName = "test: backbuffer rectangle";
    const PipelineHandle first = device.createGraphicsPipeline(desc);
    const PipelineHandle second = device.createGraphicsPipeline(desc);
    REQUIRE(first.isValid());
    REQUIRE(second.isValid());

    // The depth target is shared by the frames in flight: its transition each frame also orders this frame's
    // depth writes after the previous frame's. It follows the backbuffer's size.
    TextureHandle depth;
    kay::platform::Extent2D depthSize;
    u32 drawn = 0;
    for (u32 attempt = 0; attempt < 200 && drawn < 8; ++attempt)
    {
        if (!fixture.beginFrame())
        {
            continue;
        }
        if (!depth.isValid() || depthSize != device.backbufferSize())
        {
            device.destroyTexture(depth);
            depthSize = device.backbufferSize();
            TextureDesc depthDesc;
            depthDesc.width = depthSize.width;
            depthDesc.height = depthSize.height;
            depthDesc.format = Format::D32Float;
            depthDesc.usage = TextureUsage::DepthAttachment;
            depthDesc.debugName = "test: depth";
            depth = device.createTexture(depthDesc);
            REQUIRE(depth.isValid());
        }
        CommandList commands = device.commandList();
        commands.transition(depth, TextureState::DepthAttachment);
        beginRendering(commands, device.backbuffer(), depth);
        // The first pipeline is destroyed while a frame that uses it is being recorded: it stays alive until
        // the GPU has finished that frame.
        commands.bindPipeline(drawn < 4 ? first : second);
        RectConstants rect;
        rect.color = {0.1f * static_cast<f32>(drawn), 0.5f, 0.2f, 1.0f};
        drawRect(commands, rect);
        commands.endRendering();
        if (drawn == 3)
        {
            device.destroyPipeline(first);
        }
        device.endFrame();
        ++drawn;
    }
    CHECK(drawn == 8u);
    CHECK_FALSE(device.isAlive(first));
    device.waitIdle();
    checkNoMessages(device);
}
