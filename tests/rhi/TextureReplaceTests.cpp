// SPDX-License-Identifier: MIT
// Device::replaceTexture: a texture gets another image, and whoever uses it notices nothing but the image.
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;

// Mirror of the push constants of texture_read_test.slang: 24 bytes.
struct TextureReadConstants
{
    u64 values = 0;
    u32 texture = 0;
    u32 level = 0;
    std::array<u32, 2> size{};
};
static_assert(sizeof(TextureReadConstants) == 24);

using Texel = std::array<f32, 4>;

[[nodiscard]] TextureHandle createTexture(Device& device, u32 width, u32 height, u32 levels)
{
    kay::rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.mipLevels = levels;
    desc.format = kay::rhi::Format::Rgba8Unorm;
    desc.usage = kay::rhi::TextureUsage::Sampled | kay::rhi::TextureUsage::CopySource;
    desc.debugName = "test: replaced";
    const TextureHandle texture = device.createTexture(desc);
    REQUIRE(texture.isValid());
    return texture;
}

// Every level of one gray.
[[nodiscard]] TextureHandle grayTexture(Device& device, u32 width, u32 height, u32 levels, u8 gray)
{
    const TextureHandle texture = createTexture(device, width, height, levels);
    for (u32 level = 0; level < levels; ++level)
    {
        const std::vector<std::byte> pixels(
            usize{std::max(1u, width >> level)} * std::max(1u, height >> level) * 4, std::byte{gray});
        REQUIRE(device.uploadTexture(texture, level, pixels));
    }
    return texture;
}

[[nodiscard]] PipelineHandle createReadPipeline(Device& device)
{
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "texture_read_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc desc;
    desc.shader = *shader;
    desc.debugName = "test: read a texture";
    const PipelineHandle pipeline = device.createComputePipeline(desc);
    REQUIRE(pipeline.isValid());
    return pipeline;
}

[[nodiscard]] BufferHandle createTexelBuffer(Device& device, usize count)
{
    kay::rhi::BufferDesc desc;
    desc.size = count * sizeof(Texel);
    desc.debugName = "test: texels";
    const BufferHandle buffer = device.createBuffer(desc);
    REQUIRE(buffer.isValid());
    return buffer;
}

// Copies level 0 of the texture with this bindless index, `width` x `height` pixels of it, into `buffer`.
void recordRead(CommandList& commands, const Device& device, PipelineHandle pipeline, u32 textureIndex,
                u32 width, u32 height, BufferHandle buffer)
{
    TextureReadConstants constants;
    constants.values = device.bufferAddress(buffer);
    constants.texture = textureIndex;
    constants.size = {width, height};
    commands.bindPipeline(pipeline);
    commands.pushConstants(constants);
    commands.dispatch((width + 3) / 4, (height + 3) / 4, 1);
}

// Whether every texel of `buffer` is of this gray.
[[nodiscard]] bool isGray(Device& device, BufferHandle buffer, usize count, u8 gray)
{
    std::vector<Texel> texels(count);
    REQUIRE(device.readBuffer(buffer, 0, std::as_writable_bytes(std::span(texels))));
    const f32 value = static_cast<f32>(gray) / 255.0f;
    return std::ranges::all_of(texels, [value](const Texel& texel)
                               { return std::abs(texel[0] - value) < 0.001f && texel[0] == texel[3]; });
}

} // namespace

TEST_CASE("rhi::Device: a texture with another image keeps its handle and its bindless index")
{
    kay::rhi::DeviceDesc deviceDesc;
    deviceDesc.applicationName = "kay-tests";
    std::optional<Device> device = Device::create(deviceDesc);
    REQUIRE(device.has_value());
    const PipelineHandle pipeline = createReadPipeline(*device);
    const BufferHandle buffer = createTexelBuffer(*device, 64);

    const TextureHandle texture = grayTexture(*device, 4, 4, 3, 50);
    const u32 index = device->textureIndex(texture);
    const u64 videoMemory = device->memoryStats().videoMemoryUsed;
    // Of another size, and with another number of levels.
    for (const u8 gray : {u8{100}, u8{150}, u8{200}})
    {
        CAPTURE(gray);
        const TextureHandle replacement = grayTexture(*device, 8, 8, 1, gray);
        REQUIRE(device->replaceTexture(texture, replacement));
        CHECK(device->isAlive(texture));
        CHECK_FALSE(device->isAlive(replacement));
        CHECK(device->textureIndex(texture) == index);
        CHECK(device->memoryStats().liveTextures == 1u);

        // Shaders and copies both see the new one.
        REQUIRE(device->submitImmediate([&](CommandList& commands)
                                        { recordRead(commands, *device, pipeline, index, 8, 8, buffer); }));
        CHECK(isGray(*device, buffer, 64, gray));
        const std::optional<std::vector<std::byte>> read = device->readTexture(texture, 0);
        REQUIRE(read.has_value());
        CHECK(read->size() == 8u * 8u * 4u);
        CHECK(std::ranges::all_of(*read, [gray](std::byte value) { return value == std::byte{gray}; }));
    }
    // Nothing of the old ones is left.
    REQUIRE(device->replaceTexture(texture, grayTexture(*device, 4, 4, 3, 50)));
    CHECK(device->memoryStats().videoMemoryUsed == videoMemory);
    CHECK(device->memoryStats().pendingDestructions == 0u);

    CHECK(device->validationMessageCount() == 0u);
    CHECK(device->memoryBudgetOverruns() == 0u);
}

TEST_CASE("rhi::Device: a texture gets another image while the frames in flight read it")
{
    kay::tests::PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    const PipelineHandle pipeline = createReadPipeline(device);
    const TextureHandle texture = grayTexture(device, 64, 64, 1, 0);
    const u32 index = device.textureIndex(texture);

    constexpr u32 kFrames = 12;
    constexpr usize kTexels = usize{64} * 64;
    std::vector<BufferHandle> buffers;
    for (u32 frame = 0; frame < kFrames; ++frame)
    {
        CAPTURE(frame);
        const auto gray = static_cast<u8>(20 * frame);
        const TextureHandle replacement = grayTexture(device, 64, 64, 1, gray);
        // Between two frames or inside one, with the ones before still on the GPU.
        const bool inside = frame % 2 == 0;
        if (!inside)
        {
            REQUIRE(device.replaceTexture(texture, replacement));
        }
        REQUIRE(fixture.beginFrame());
        if (inside)
        {
            REQUIRE(device.replaceTexture(texture, replacement));
        }
        CommandList commands = device.commandList();
        buffers.push_back(createTexelBuffer(device, kTexels));
        recordRead(commands, device, pipeline, index, 64, 64, buffers.back());
        device.clearBackbuffer(0.0f, 0.0f, 0.0f);
        device.endFrame();
    }
    for (u32 frame = 0; frame < kFrames; ++frame)
    {
        CAPTURE(frame);
        CHECK(isGray(device, buffers[frame], kTexels, static_cast<u8>(20 * frame)));
    }
    CHECK(device.memoryStats().liveTextures == 1u);
    CHECK(device.validationMessageCount() == 0u);
}
