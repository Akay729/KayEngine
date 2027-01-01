// SPDX-License-Identifier: MIT
// Textures: creation, uploads of every mip level, readback, bindless indices and their reuse. These tests
// need a Vulkan 1.3 driver; a software one (Mesa's llvmpipe) is enough.
#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/core/Types.h"
#include "kay/import/ImageFile.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureUsage;
using kay::tests::ExpectedErrors;
using kay::tests::PresentFixture;

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

[[nodiscard]] TextureHandle createTexture(Device& device, u32 width, u32 height, u32 mipLevels, Format format,
                                          TextureUsage usage, const char* name)
{
    TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.mipLevels = mipLevels;
    desc.format = format;
    desc.usage = usage;
    desc.debugName = name;
    return device.createTexture(desc);
}

// A colorful image with every mip level, from the assets module, as the sandbox will load them.
[[nodiscard]] kay::assets::Image makeImage(u32 width, u32 height)
{
    std::vector<std::byte> pixels(usize{width} * height * kay::assets::kImageBytesPerPixel);
    for (usize i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<std::byte>((i * 37u + i / 4u * 11u) & 0xFFu);
    }
    return kay::assets::imageFromPixels(width, height, std::move(pixels), "test: image");
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("rhi::Device: a texture keeps every mip level uploaded into it")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    // 16x8 down to 1x1: five levels, with odd and even sides.
    const kay::assets::Image image = makeImage(16, 8);
    REQUIRE(image.levels.size() == 5u);
    const auto levels = static_cast<u32>(image.levels.size());
    const TextureHandle texture =
        createTexture(*device, image.width, image.height, levels, Format::Rgba8Srgb,
                      TextureUsage::Sampled | TextureUsage::CopySource, "test: 16x8");
    REQUIRE(texture.isValid());
    CHECK(device->isAlive(texture));
    for (u32 level = 0; level < levels; ++level)
    {
        CAPTURE(level);
        REQUIRE(device->uploadTexture(texture, level, image.levelPixels(level)));
    }

    // The bytes come back unchanged: copies do not convert sRGB.
    for (u32 level = 0; level < 2; ++level)
    {
        CAPTURE(level);
        const std::optional<std::vector<std::byte>> read = device->readTexture(texture, level);
        REQUIRE(read.has_value());
        CHECK(std::ranges::equal(*read, image.levelPixels(level)));
    }
    CHECK(device->memoryStats().liveTextures == 1u);

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a one-byte format keeps rows of any length")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    // Rows of 7 bytes, not a multiple of 4, after another upload that leaves the staging buffer at an odd
    // byte count.
    constexpr u32 kWidth = 7;
    constexpr u32 kHeight = 5;
    std::vector<std::byte> pixels(usize{kWidth} * kHeight);
    for (usize i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<std::byte>((i * 37u + 5u) & 0xFFu);
    }
    const TextureHandle first = createTexture(*device, kWidth, kHeight, 1, Format::R8Unorm,
                                              TextureUsage::Sampled | TextureUsage::CopySource, "test: R8");
    const TextureHandle second = createTexture(*device, kWidth, kHeight, 1, Format::R8Unorm,
                                               TextureUsage::Sampled | TextureUsage::CopySource, "test: R8");
    REQUIRE(first.isValid());
    REQUIRE(second.isValid());
    REQUIRE(device->uploadTexture(first, 0, pixels));
    REQUIRE(device->uploadTexture(second, 0, pixels));
    for (const TextureHandle texture : {first, second})
    {
        const std::optional<std::vector<std::byte>> read = device->readTexture(texture, 0);
        REQUIRE(read.has_value());
        CHECK(std::ranges::equal(*read, pixels));
    }

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a texture larger than the staging buffer uploads in bands of rows")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    // 4096x1024 in Rgba16Float is 32 MiB, as large as the staging buffer, which a small upload already uses
    // in part: the level is copied in two bands.
    constexpr u32 kWidth = 4096;
    constexpr u32 kHeight = 1024;
    std::vector<std::byte> pixels(usize{kWidth} * kHeight * 8);
    for (usize i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<std::byte>((i * 13u + i / 8192u) & 0xFFu);
    }
    const TextureHandle small =
        createTexture(*device, 4, 4, 1, Format::Rgba8Unorm, TextureUsage::Sampled, "test: small");
    const TextureHandle large =
        createTexture(*device, kWidth, kHeight, 1, Format::Rgba16Float,
                      TextureUsage::Sampled | TextureUsage::CopySource, "test: large");
    REQUIRE(small.isValid());
    REQUIRE(large.isValid());
    REQUIRE(device->uploadTexture(small, 0, std::span(pixels).first(4 * 4 * 4)));
    REQUIRE(device->uploadTexture(large, 0, pixels));

    const std::optional<std::vector<std::byte>> read = device->readTexture(large, 0);
    REQUIRE(read.has_value());
    CHECK(std::ranges::equal(*read, pixels));

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: textures of every format and usage can be created")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const TextureHandle color = createTexture(
        *device, 64, 32, 1, Format::Rgba16Float,
        TextureUsage::ColorAttachment | TextureUsage::Sampled | TextureUsage::CopySource, "test: HDR target");
    const TextureHandle depth = createTexture(
        *device, 64, 32, 1, Format::D32Float,
        TextureUsage::DepthAttachment | TextureUsage::Sampled | TextureUsage::CopySource, "test: depth");
    const TextureHandle normals =
        createTexture(*device, 64, 32, 1, Format::Rg16Snorm,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: G-buffer normals");
    const TextureHandle occlusion =
        createTexture(*device, 64, 32, 1, Format::R8Unorm,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: ambient occlusion");
    const TextureHandle pairs =
        createTexture(*device, 64, 32, 1, Format::Rg16Float,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: pairs of floats");
    const TextureHandle halfFloats =
        createTexture(*device, 64, 32, 1, Format::R16Float,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: half floats");
    const TextureHandle floats =
        createTexture(*device, 64, 32, 1, Format::R32Float,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: floats");
    REQUIRE(device->canDrawInto(Format::Rg11b10Float)); // as every GPU of the last ten years
    const TextureHandle smallFloats =
        createTexture(*device, 64, 32, 1, Format::Rg11b10Float,
                      TextureUsage::ColorAttachment | TextureUsage::Sampled, "test: small floats");
    const TextureHandle storage =
        createTexture(*device, 64, 32, 1, Format::Rgba16Float, TextureUsage::Storage | TextureUsage::Sampled,
                      "test: storage");
    const TextureHandle data =
        createTexture(*device, 64, 32, 7, Format::Rgba8Unorm, TextureUsage::Sampled, "test: data with mips");
    REQUIRE(color.isValid());
    REQUIRE(depth.isValid());
    REQUIRE(normals.isValid());
    REQUIRE(occlusion.isValid());
    REQUIRE(pairs.isValid());
    REQUIRE(halfFloats.isValid());
    REQUIRE(floats.isValid());
    REQUIRE(smallFloats.isValid());
    REQUIRE(storage.isValid());
    REQUIRE(data.isValid());
    CHECK(device->memoryStats().liveTextures == 10u);

    // Every texture has its own bindless index.
    std::vector<u32> indices = {device->textureIndex(color),   device->textureIndex(depth),
                                device->textureIndex(normals), device->textureIndex(occlusion),
                                device->textureIndex(pairs),   device->textureIndex(halfFloats),
                                device->textureIndex(floats),  device->textureIndex(smallFloats),
                                device->textureIndex(storage), device->textureIndex(data)};
    std::ranges::sort(indices);
    CHECK(std::ranges::adjacent_find(indices) == indices.end());

    // A never-written texture reads back with the right size (its contents are undefined).
    const std::optional<std::vector<std::byte>> depthPixels = device->readTexture(depth, 0);
    REQUIRE(depthPixels.has_value());
    CHECK(depthPixels->size() == 64u * 32u * 4u);

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: which formats can be drawn into")
{
    const std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    for (const Format format : {Format::Rgba8Unorm, Format::Rgba8Srgb, Format::Rgba16Float, Format::Rg16Snorm,
                                Format::Rg16Float, Format::D32Float})
    {
        CAPTURE(static_cast<int>(format));
        CHECK(device->canDrawInto(format));
    }
    for (const Format format : {Format::Bc4Unorm, Format::Bc6hUfloat, Format::Bc7Unorm})
    {
        CAPTURE(static_cast<int>(format));
        CHECK_FALSE(device->canDrawInto(format));
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: invalid texture requests fail without side effects")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const TextureHandle texture =
        createTexture(*device, 8, 8, 4, Format::Rgba8Srgb, TextureUsage::Sampled, "test: 8x8");
    REQUIRE(texture.isValid());
    const std::vector<std::byte> pixels(8 * 8 * 4);
    {
        const ExpectedErrors expectedErrors;
        CHECK_FALSE(
            createTexture(*device, 0, 8, 1, Format::Rgba8Srgb, TextureUsage::Sampled, "zero").isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 5, Format::Rgba8Srgb, TextureUsage::Sampled, "mips").isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 1, Format::Undefined, TextureUsage::Sampled, "format").isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 1, Format::Rgba8Srgb, TextureUsage::None, "usage").isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 1, Format::D32Float, TextureUsage::ColorAttachment, "depth as color")
                .isValid());
        CHECK_FALSE(createTexture(*device, 8, 8, 1, Format::Rgba8Srgb, TextureUsage::DepthAttachment,
                                  "color as depth")
                        .isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 2, Format::Rgba16Float, TextureUsage::Storage, "storage mips")
                .isValid());
        CHECK_FALSE(createTexture(*device, 8, 8, 2, Format::Rgba8Srgb,
                                  TextureUsage::ColorAttachment | TextureUsage::Sampled, "target mips")
                        .isValid());
        CHECK_FALSE(
            createTexture(*device, 8, 8, 2, Format::D32Float, TextureUsage::DepthAttachment, "depth mips")
                .isValid());
        // sRGB formats cannot be storage images on the GPUs the engine supports.
        CHECK_FALSE(createTexture(*device, 8, 8, 1, Format::Rgba8Srgb, TextureUsage::Storage, "sRGB storage")
                        .isValid());

        CHECK_FALSE(device->uploadTexture(texture, 4, std::span(pixels).first(4)));   // no level 4
        CHECK_FALSE(device->uploadTexture(texture, 1, pixels));                       // level 1 is 4x4
        CHECK_FALSE(device->uploadTexture(texture, 0, std::span(pixels).first(255))); // one byte short
    }
    CHECK(device->memoryStats().liveTextures == 1u);

    checkNoMessages(*device);
}

TEST_CASE("rhi::Device: a destroyed texture's bindless index is reused only after the GPU finishes with it")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    Device& device = *fixture.device;
    REQUIRE(fixture.renderFrame(0.1f));

    const TextureHandle first =
        createTexture(device, 4, 4, 1, Format::Rgba8Srgb, TextureUsage::Sampled, "test: first");
    REQUIRE(first.isValid());
    const u32 firstIndex = device.textureIndex(first);

    REQUIRE(fixture.beginFrame());
    // The frame being recorded may read the first texture's descriptor: its slot stays taken.
    device.destroyTexture(first);
    CHECK_FALSE(device.isAlive(first));
    const TextureHandle second =
        createTexture(device, 4, 4, 1, Format::Rgba8Srgb, TextureUsage::Sampled, "test: second");
    REQUIRE(second.isValid());
    CHECK(device.textureIndex(second) != firstIndex);
    device.clearBackbuffer(0.2f, 0.2f, 0.2f);
    device.endFrame();

    for (int frame = 0; frame < 4 && device.memoryStats().pendingDestructions > 0; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.3f));
    }
    REQUIRE(device.memoryStats().pendingDestructions == 0u);

    // Now the slot is free, and the next texture takes it.
    const TextureHandle third =
        createTexture(device, 4, 4, 1, Format::Rgba8Srgb, TextureUsage::Sampled, "test: third");
    REQUIRE(third.isValid());
    CHECK(device.textureIndex(third) == firstIndex);
    CHECK(third.bits() != first.bits()); // a new generation: the old handle stays stale
    CHECK_FALSE(device.isAlive(first));

    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("rhi::Device: an image from assets becomes a texture with all its mip levels")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());

    const std::optional<kay::assets::Image> image =
        kay::import::loadImage(std::string(KAY_TEST_DATA_DIR) + "/import/data/orange_16x8.jpg");
    REQUIRE(image.has_value());
    const auto levels = static_cast<u32>(image->levels.size());
    const TextureHandle texture =
        createTexture(*device, image->width, image->height, levels, Format::Rgba8Srgb,
                      TextureUsage::Sampled | TextureUsage::CopySource, "test: orange");
    REQUIRE(texture.isValid());
    for (u32 level = 0; level < levels; ++level)
    {
        REQUIRE(device->uploadTexture(texture, level, image->levelPixels(level)));
    }
    const std::optional<std::vector<std::byte>> lastLevel = device->readTexture(texture, levels - 1);
    REQUIRE(lastLevel.has_value());
    CHECK(std::ranges::equal(*lastLevel, image->levelPixels(levels - 1)));

    checkNoMessages(*device);
}
