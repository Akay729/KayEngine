// SPDX-License-Identifier: MIT
// The compressed formats (BC4, BC5, BC7): the sizes in blocks, the copies of levels of any size, and what the
// shaders read against a decoder on the CPU.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "BlockDecoder.h"
#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::rhi::BufferHandle;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;
using kay::rhi::TextureUsage;
using kay::tests::BlockFormat;
using kay::tests::ExpectedErrors;

struct CompressedFormat
{
    Format format = Format::Undefined;
    BlockFormat blocks = BlockFormat::Bc7;
};
constexpr std::array kCompressedFormats = {CompressedFormat{Format::Bc4Unorm, BlockFormat::Bc4},
                                           CompressedFormat{Format::Bc5Unorm, BlockFormat::Bc5},
                                           CompressedFormat{Format::Bc7Unorm, BlockFormat::Bc7},
                                           CompressedFormat{Format::Bc7Srgb, BlockFormat::Bc7}};

// Mirror of the push constants of texture_read_test.slang: 24 bytes.
struct TextureReadConstants
{
    u64 values = 0;
    u32 texture = 0;
    u32 level = 0;
    std::array<u32, 2> size{};
};
static_assert(sizeof(TextureReadConstants) == 24);

[[nodiscard]] std::optional<Device> createTestDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// Blocks of random bits: every one is an image, in one of the modes of the format. Among those of BC7 only
// the ones whose first byte is 0 are reserved, and they are left out.
[[nodiscard]] std::vector<std::byte> randomBlocks(Format format, u32 width, u32 height, u32 seed)
{
    std::minstd_rand random(seed);
    std::vector<std::byte> blocks(static_cast<usize>(kay::rhi::formatImageBytes(format, width, height)));
    for (usize i = 0; i < blocks.size(); ++i)
    {
        const u32 value = (static_cast<u32>(random()) >> 8) & 0xFFu;
        blocks[i] = static_cast<std::byte>(i % 16 == 0 && value == 0 ? 1u : value);
    }
    return blocks;
}

// The value, from 0 to 1, of texel `texel` of a block of BC4, or of one of the two halves of a block of BC5:
// exact, while the decoder of bc7enc_rdo cuts it to 8 bits.
[[nodiscard]] f32 decodeBc4(const std::byte* block, u32 texel)
{
    const auto byteAt = [block](usize i)
    {
        return std::to_integer<u64>(block[i]);
    };
    u64 selectors = 0;
    for (usize i = 0; i < 6; ++i)
    {
        selectors |= byteAt(2 + i) << (8 * i);
    }
    const auto selector = static_cast<u32>((selectors >> (3 * texel)) & 7u);
    const auto first = static_cast<f32>(byteAt(0)) / 255.0f;
    const auto second = static_cast<f32>(byteAt(1)) / 255.0f;
    if (selector < 2)
    {
        return selector == 0 ? first : second;
    }
    // Six steps between the two values, or four and then 0 and 1.
    const u32 steps = first > second ? 7 : 5;
    if (selector > steps)
    {
        return selector == 6 ? 0.0f : 1.0f;
    }
    const f32 weight = static_cast<f32>(selector - 1) / static_cast<f32>(steps);
    return first + (second - first) * weight;
}

// A texture of `format` with all its levels, and the blocks of each.
struct TestTexture
{
    TextureHandle handle;
    u32 width = 0;
    u32 height = 0;
    std::vector<std::vector<std::byte>> levels;

    [[nodiscard]] u32 levelWidth(u32 level) const { return std::max(1u, width >> level); }
    [[nodiscard]] u32 levelHeight(u32 level) const { return std::max(1u, height >> level); }
};

[[nodiscard]] TestTexture makeTexture(Device& device, Format format, u32 width, u32 height)
{
    TestTexture texture;
    texture.width = width;
    texture.height = height;
    kay::rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.mipLevels = kay::assets::mipLevelCount(width, height);
    desc.format = format;
    desc.usage = TextureUsage::Sampled | TextureUsage::CopySource;
    desc.debugName = "test: compressed";
    texture.handle = device.createTexture(desc);
    REQUIRE(texture.handle.isValid());
    for (u32 level = 0; level < desc.mipLevels; ++level)
    {
        CAPTURE(level);
        texture.levels.push_back(
            randomBlocks(format, texture.levelWidth(level), texture.levelHeight(level), 7 + level));
        REQUIRE(device.uploadTexture(texture.handle, level, texture.levels.back()));
    }
    return texture;
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("rhi::formatImageBytes: the compressed formats count whole blocks")
{
    using kay::rhi::formatBytesPerPixel;
    using kay::rhi::formatImageBytes;
    CHECK(formatImageBytes(Format::Rgba8Srgb, 13, 7) == 13u * 7u * 4u);
    CHECK(formatImageBytes(Format::Rgba16Float, 3, 1) == 24u);
    CHECK(formatImageBytes(Format::Bc7Srgb, 13, 7) == 4u * 2u * 16u);
    CHECK(formatImageBytes(Format::Bc5Unorm, 4, 4) == 16u);
    CHECK(formatImageBytes(Format::Bc6hUfloat, 5, 5) == 64u);
    CHECK(formatImageBytes(Format::Bc4Unorm, 5, 4) == 16u);
    CHECK(formatImageBytes(Format::Bc4Unorm, 1, 1) == 8u);
    CHECK(formatImageBytes(Format::Undefined, 16, 16) == 0u);
    CHECK(formatBytesPerPixel(Format::Rgba8Unorm) == 4u);
    CHECK(formatBytesPerPixel(Format::Bc7Unorm) == 0u);
    // A quarter of RGBA8: what the compression is for.
    CHECK(formatImageBytes(Format::Bc7Srgb, 2048, 2048) * 4 ==
          formatImageBytes(Format::Rgba8Srgb, 2048, 2048));
}

TEST_CASE("rhi::Device: compressed textures of any size keep the blocks uploaded into them")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    for (const CompressedFormat& format : kCompressedFormats)
    {
        // Odd sides, sides smaller than a block, and levels down to one pixel.
        for (const auto& [width, height] : {std::array{16u, 8u}, std::array{13u, 7u}, std::array{2u, 1u}})
        {
            CAPTURE(static_cast<u32>(format.format));
            CAPTURE(width);
            const TestTexture texture = makeTexture(*device, format.format, width, height);
            for (u32 level = 0; level < texture.levels.size(); ++level)
            {
                CAPTURE(level);
                const std::optional<std::vector<std::byte>> read = device->readTexture(texture.handle, level);
                REQUIRE(read.has_value());
                CHECK(std::ranges::equal(*read, texture.levels[level]));
            }
            device->destroyTexture(texture.handle);
        }
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a compressed level larger than the staging buffer uploads in bands of blocks")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    // 8192 x 4096 in BC7 is 32 MiB, as large as the staging buffer, which another upload uses in part.
    const TestTexture small = makeTexture(*device, Format::Bc7Unorm, 4, 4);
    kay::rhi::TextureDesc desc;
    desc.width = 8192;
    desc.height = 4094; // the last row of blocks goes past the end
    desc.format = Format::Bc7Unorm;
    desc.usage = TextureUsage::Sampled | TextureUsage::CopySource;
    desc.debugName = "test: large and compressed";
    const TextureHandle large = device->createTexture(desc);
    REQUIRE(large.isValid());
    const std::vector<std::byte> blocks = randomBlocks(desc.format, desc.width, desc.height, 3);
    REQUIRE(device->uploadTexture(large, 0, blocks));
    const std::optional<std::vector<std::byte>> read = device->readTexture(large, 0);
    REQUIRE(read.has_value());
    CHECK(std::ranges::equal(*read, blocks));
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: shaders read from a compressed texture what a decoder on the CPU reads")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "texture_read_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.debugName = "test: read a texture";
    const PipelineHandle pipeline = device->createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());

    for (const CompressedFormat& format : kCompressedFormats)
    {
        CAPTURE(static_cast<u32>(format.format));
        // 45 blocks in the first level: with random bits, all the modes of BC7.
        const TestTexture texture = makeTexture(*device, format.format, 61, 35);
        for (u32 level = 0; level < texture.levels.size(); ++level)
        {
            CAPTURE(level);
            const u32 width = texture.levelWidth(level);
            const u32 height = texture.levelHeight(level);
            const usize count = usize{width} * height;
            kay::rhi::BufferDesc bufferDesc;
            bufferDesc.size = count * sizeof(std::array<f32, 4>);
            bufferDesc.debugName = "test: texels";
            const BufferHandle buffer = device->createBuffer(bufferDesc);
            REQUIRE(buffer.isValid());
            TextureReadConstants constants;
            constants.values = device->bufferAddress(buffer);
            constants.texture = device->textureIndex(texture.handle);
            constants.level = level;
            constants.size = {width, height};
            REQUIRE(device->submitImmediate(
                [&](kay::rhi::CommandList& commands)
                {
                    commands.bindPipeline(pipeline);
                    commands.pushConstants(constants);
                    commands.dispatch((width + 3) / 4, (height + 3) / 4, 1);
                }));
            std::vector<std::array<f32, 4>> texels(count);
            REQUIRE(device->readBuffer(buffer, 0, std::as_writable_bytes(std::span(texels))));
            device->destroyBuffer(buffer);

            // BC7 is exact by definition. The GPUs round the weights of BC4 and BC5: measured, up to 1.7 /
            // 255 on a Radeon and 1.4 / 255 on llvmpipe. The sRGB curve is their own approximation too, 0.5 /
            // 255.
            const bool interpolated = format.blocks != BlockFormat::Bc7;
            const f32 tolerance = (interpolated                       ? 2.0f
                                   : format.format == Format::Bc7Srgb ? 0.75f
                                                                      : 0.01f) /
                                  255.0f;
            const std::vector<std::byte>& blocks = texture.levels[level];
            const std::vector<std::byte> decoded =
                kay::tests::decodeBlocks(format.blocks, width, height, blocks);
            f32 worst = 0.0f;
            for (u32 i = 0; i < count; ++i)
            {
                const u32 x = i % width;
                const u32 y = i / width;
                const usize block = usize{y / 4} * ((width + 3) / 4) + x / 4;
                const u32 texel = (y % 4) * 4 + x % 4;
                for (u32 channel = 0; channel < 4; ++channel)
                {
                    f32 value =
                        static_cast<f32>(std::to_integer<u32>(decoded[usize{i} * 4 + channel])) / 255.0f;
                    if (format.blocks == BlockFormat::Bc4 && channel == 0)
                    {
                        value = decodeBc4(blocks.data() + block * 8, texel);
                    }
                    else if (format.blocks == BlockFormat::Bc5 && channel < 2)
                    {
                        value = decodeBc4(blocks.data() + block * 16 + channel * 8, texel);
                    }
                    else if (format.format == Format::Bc7Srgb && channel < 3)
                    {
                        value = kay::assets::srgbToLinear(value);
                    }
                    worst = std::max(worst, std::abs(texels[i][channel] - value));
                }
            }
            CHECK(worst <= tolerance);
        }
        device->destroyTexture(texture.handle);
    }
    device->destroyPipeline(pipeline);
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: compressed textures are only for sampling and need the size of their blocks")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const ExpectedErrors expected;
    kay::rhi::TextureDesc desc;
    desc.width = 16;
    desc.height = 16;
    desc.format = Format::Bc7Unorm;
    desc.usage = TextureUsage::ColorAttachment;
    desc.debugName = "test: a compressed target";
    CHECK_FALSE(device->createTexture(desc).isValid());

    desc.usage = TextureUsage::Sampled;
    const TextureHandle texture = device->createTexture(desc);
    REQUIRE(texture.isValid());
    const std::vector<std::byte> bytes(16 * 16 * 4);
    CHECK_FALSE(device->uploadTexture(texture, 0, bytes)); // as if it were RGBA8
    CHECK(device->uploadTexture(texture, 0, std::span(bytes).first(256)));
    checkNoMessages(*device);
}
