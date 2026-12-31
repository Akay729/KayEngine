// SPDX-License-Identifier: MIT
// Device::reloadShaders: a pipeline created with a shader file is rebuilt when the file changes, under the
// same handle, and keeps its shader when the new file cannot make a pipeline. The shaders are
// tests/shaders/reload_red.slang and reload_green.slang, which differ only in their color: the tests copy one
// or the other over a file in a scratch folder and look at what the GPU draws.
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

#if !defined(KAY_TEST_SHADER_DIR) || !defined(KAY_SHADER_DIR)
#    error "KAY_TEST_SHADER_DIR and KAY_SHADER_DIR must name the compiled shaders (tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::rhi::BufferDesc;
using kay::rhi::BufferHandle;
using kay::rhi::ColorTarget;
using kay::rhi::CommandList;
using kay::rhi::ComputePipelineDesc;
using kay::rhi::CullMode;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::GraphicsPipelineDesc;
using kay::rhi::LoadOp;
using kay::rhi::PipelineHandle;
using kay::rhi::RenderingDesc;
using kay::rhi::ShaderReloadResult;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::ExpectedErrors;
using kay::tests::PresentFixture;
using kay::tests::ScratchDirectory;

constexpr u32 kTargetSize = 8;
using Rgba8 = std::array<u8, 4>;
constexpr Rgba8 kRed = {255, 0, 0, 255};
constexpr Rgba8 kGreen = {0, 255, 0, 255};
using Color = std::array<f32, 4>;
constexpr Color kRedColor = {1.0f, 0.0f, 0.0f, 1.0f};
constexpr Color kGreenColor = {0.0f, 1.0f, 0.0f, 1.0f};

// Mirror of the push constants of tests/shaders/reload_*.slang: 8 bytes.
struct ReloadConstants
{
    u64 output = 0; // Device::bufferAddress of a buffer of at least 16 bytes, for csMain
};
static_assert(sizeof(ReloadConstants) == 8);

[[nodiscard]] std::vector<std::byte> readTestShader(std::string_view name)
{
    std::optional<std::vector<std::byte>> bytes =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / std::filesystem::path(name));
    REQUIRE(bytes.has_value());
    return *bytes;
}

void writeFile(const std::filesystem::path& path, std::span<const std::byte> bytes)
{
    REQUIRE(kay::writeBinaryFile(path, bytes));
}

void checkResult(const ShaderReloadResult& result, u32 checked, u32 reloaded, u32 failed)
{
    CHECK(result.checked == checked);
    CHECK(result.reloaded == reloaded);
    CHECK(result.failed == failed);
}

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

[[nodiscard]] GraphicsPipelineDesc triangleDesc(std::span<const std::byte> shader, Format format,
                                                const std::filesystem::path& shaderPath)
{
    GraphicsPipelineDesc desc;
    desc.shader = shader;
    desc.shaderPath = shaderPath;
    desc.colorFormats = {format};
    desc.cullMode = CullMode::None;
    desc.debugName = "test: reload triangle";
    return desc;
}

// Draws the pipeline's triangle over the whole target and returns the color of its middle pixel.
[[nodiscard]] Rgba8 drawnColor(Device& device, PipelineHandle pipeline, TextureHandle target)
{
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(target, TextureState::ColorAttachment);
            RenderingDesc rendering;
            rendering.colorTargets[0] = ColorTarget{target, LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f}, {}};
            commands.beginRendering(rendering);
            commands.bindPipeline(pipeline);
            commands.pushConstants(ReloadConstants{});
            commands.draw(3);
            commands.endRendering();
        }));
    const std::optional<std::vector<std::byte>> pixels = device.readTexture(target, 0);
    REQUIRE(pixels.has_value());
    const usize middle = (usize{kTargetSize / 2} * kTargetSize + kTargetSize / 2) * 4;
    Rgba8 pixel{};
    std::memcpy(pixel.data(), pixels->data() + middle, pixel.size());
    return pixel;
}

// Runs the compute pipeline, which writes its color into `output`, and reads the color back.
[[nodiscard]] Color computedColor(Device& device, PipelineHandle pipeline, BufferHandle output)
{
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            commands.bindPipeline(pipeline);
            commands.pushConstants(ReloadConstants{device.bufferAddress(output)});
            commands.dispatch(1, 1);
        }));
    Color color{};
    REQUIRE(device.readBuffer(output, 0, std::as_writable_bytes(std::span(color))));
    return color;
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("rhi::Device: reloadShaders rebuilds a changed pipeline under the same handle")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> red = readTestShader("reload_red.spv");
    const std::vector<std::byte> green = readTestShader("reload_green.spv");
    const ScratchDirectory scratch("kay-reload-tests");
    const std::filesystem::path path = scratch.path() / "reload.spv";
    writeFile(path, red);

    TextureDesc targetDesc;
    targetDesc.width = kTargetSize;
    targetDesc.height = kTargetSize;
    targetDesc.format = Format::Rgba8Unorm;
    targetDesc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
    targetDesc.debugName = "test: reload target";
    const TextureHandle target = device->createTexture(targetDesc);
    const PipelineHandle pipeline =
        device->createGraphicsPipeline(triangleDesc(red, Format::Rgba8Unorm, path));
    REQUIRE(target.isValid());
    REQUIRE(pipeline.isValid());
    CHECK(drawnColor(*device, pipeline, target) == kRed);

    // The file has not changed: nothing to rebuild.
    checkResult(device->reloadShaders(), 1, 0, 0);

    writeFile(path, green);
    checkResult(device->reloadShaders(), 1, 1, 0);
    CHECK(device->isAlive(pipeline));
    CHECK(drawnColor(*device, pipeline, target) == kGreen);
    // Once rebuilt, the same file is no change.
    checkResult(device->reloadShaders(), 1, 0, 0);

    SUBCASE("a file that is not SPIR-V leaves the pipeline as it was")
    {
        const std::array<std::byte, 8> garbage{};
        writeFile(path, garbage);
        const ExpectedErrors expectedErrors;
        checkResult(device->reloadShaders(), 1, 0, 1);
    }
    SUBCASE("SPIR-V without the pipeline's entry points leaves it as it was")
    {
        // draw_test.spv has vsRect and psRect, not vsMain and psMain.
        writeFile(path, readTestShader("draw_test.spv"));
        const ExpectedErrors expectedErrors;
        checkResult(device->reloadShaders(), 1, 0, 1);
    }
    SUBCASE("a missing file leaves the pipeline as it was")
    {
        std::error_code error;
        REQUIRE(std::filesystem::remove(path, error));
        const ExpectedErrors expectedErrors;
        checkResult(device->reloadShaders(), 1, 0, 1);
    }
    CHECK(device->isAlive(pipeline));
    CHECK(drawnColor(*device, pipeline, target) == kGreen);

    // A good file later is picked up as usual.
    writeFile(path, red);
    checkResult(device->reloadShaders(), 1, 1, 0);
    CHECK(drawnColor(*device, pipeline, target) == kRed);

    // A destroyed pipeline is no longer checked.
    device->destroyPipeline(pipeline);
    checkResult(device->reloadShaders(), 0, 0, 0);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: reloadShaders rebuilds compute pipelines, and every pipeline of a file")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> red = readTestShader("reload_red.spv");
    const std::vector<std::byte> green = readTestShader("reload_green.spv");
    const ScratchDirectory scratch("kay-reload-tests");
    const std::filesystem::path path = scratch.path() / "reload.spv";
    writeFile(path, red);

    BufferDesc outputDesc;
    outputDesc.size = sizeof(Color);
    outputDesc.debugName = "test: reload output";
    const BufferHandle output = device->createBuffer(outputDesc);
    ComputePipelineDesc computeDesc;
    computeDesc.shader = red;
    computeDesc.shaderPath = path;
    computeDesc.debugName = "test: reload compute";
    const PipelineHandle compute = device->createComputePipeline(computeDesc);
    // Two more pipelines of the same SPIR-V: one from the same file, one without a file.
    const PipelineHandle graphics =
        device->createGraphicsPipeline(triangleDesc(red, Format::Rgba8Unorm, path));
    const PipelineHandle withoutFile =
        device->createGraphicsPipeline(triangleDesc(red, Format::Rgba8Unorm, {}));
    REQUIRE(output.isValid());
    REQUIRE(compute.isValid());
    REQUIRE(graphics.isValid());
    REQUIRE(withoutFile.isValid());
    CHECK(computedColor(*device, compute, output) == kRedColor);

    writeFile(path, green);
    checkResult(device->reloadShaders(), 2, 2, 0);
    CHECK(computedColor(*device, compute, output) == kGreenColor);

    device->destroyPipeline(graphics);
    checkResult(device->reloadShaders(), 1, 0, 0);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a pipeline whose vertex shader has a module of its own, and its reload")
{
    const std::vector<std::byte> red = readTestShader("reload_red.spv");
    const std::vector<std::byte> green = readTestShader("reload_green.spv");
    // A module without vertex shaders: the one of the pass "Lighting".
    const std::optional<std::vector<std::byte>> fragmentOnly =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "lighting.spv");
    REQUIRE(fragmentOnly.has_value());
    const ScratchDirectory scratch("kay-shader-reload-vertex");
    const std::filesystem::path fragmentPath = scratch.path() / "fragment.spv";
    const std::filesystem::path vertexPath = scratch.path() / "vertex.spv";
    writeFile(fragmentPath, green);
    writeFile(vertexPath, red);

    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    TextureDesc textureDesc;
    textureDesc.width = kTargetSize;
    textureDesc.height = kTargetSize;
    textureDesc.format = Format::Rgba8Unorm;
    textureDesc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
    const TextureHandle target = device->createTexture(textureDesc);
    REQUIRE(target);
    GraphicsPipelineDesc desc = triangleDesc(green, Format::Rgba8Unorm, fragmentPath);
    desc.vertexShader = red;
    desc.vertexShaderPath = vertexPath;
    const PipelineHandle pipeline = device->createGraphicsPipeline(desc);
    REQUIRE(pipeline);
    CHECK((drawnColor(*device, pipeline, target) == kGreen)); // the fragment shader of `shader`
    checkResult(device->reloadShaders(), 1, 0, 0);

    // Either file rebuilds the pipeline.
    writeFile(fragmentPath, red);
    checkResult(device->reloadShaders(), 1, 1, 0);
    CHECK((drawnColor(*device, pipeline, target) == kRed));
    writeFile(vertexPath, green);
    checkResult(device->reloadShaders(), 1, 1, 0);
    CHECK((drawnColor(*device, pipeline, target) == kRed));
    checkResult(device->reloadShaders(), 1, 0, 0);
    {
        // The entry point is looked for in the module of the vertex shader, and in no other.
        const ExpectedErrors expectedErrors;
        writeFile(vertexPath, *fragmentOnly);
        checkResult(device->reloadShaders(), 1, 0, 1);
        std::error_code error;
        REQUIRE(std::filesystem::remove(vertexPath, error));
        checkResult(device->reloadShaders(), 1, 0, 1);
    }
    CHECK((drawnColor(*device, pipeline, target) == kRed));
    CHECK(device->validationMessageCount() == 0u);
}

TEST_CASE("rhi::Device: a pipeline reloaded between frames waits for the frames that use it")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    const std::vector<std::byte> red = readTestShader("reload_red.spv");
    const std::vector<std::byte> green = readTestShader("reload_green.spv");
    const ScratchDirectory scratch("kay-reload-tests");
    const std::filesystem::path path = scratch.path() / "reload.spv";
    writeFile(path, red);
    const PipelineHandle pipeline =
        device.createGraphicsPipeline(triangleDesc(red, device.backbufferFormat(), path));
    REQUIRE(pipeline.isValid());

    // The frames in flight still run the old pipeline when it is replaced: the validation layer reports a
    // pipeline destroyed while the GPU uses it, so a clean run shows that the old one waited for them.
    constexpr u32 kFrames = 8;
    u32 drawn = 0;
    u32 reloaded = 0;
    for (u32 attempt = 0; attempt < 100 && drawn < kFrames; ++attempt)
    {
        if (!fixture.beginFrame())
        {
            continue;
        }
        CommandList commands = device.commandList();
        RenderingDesc rendering;
        rendering.colorTargets[0] =
            ColorTarget{device.backbuffer(), LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f}, {}};
        commands.beginRendering(rendering);
        commands.bindPipeline(pipeline);
        commands.pushConstants(ReloadConstants{});
        commands.draw(3);
        commands.endRendering();
        device.endFrame();
        ++drawn;
        // Between two frames, as the sandbox does after F5; the file alternates between the two colors.
        writeFile(path, drawn % 2 == 1 ? std::span<const std::byte>(green) : std::span<const std::byte>(red));
        const ShaderReloadResult result = device.reloadShaders();
        CHECK(result.failed == 0u);
        reloaded += result.reloaded;
    }
    CHECK(drawn == kFrames);
    CHECK(reloaded == kFrames);
    CHECK(device.isAlive(pipeline));
    device.waitIdle();
    checkNoMessages(device);
}
