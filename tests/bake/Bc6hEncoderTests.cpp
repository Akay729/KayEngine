// SPDX-License-Identifier: MIT
// The BC6H encoder of the lightmaps against the decoder of the GPU: each mode of the format gives the colors
// that the encoder says, and light loses little.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/bake/Bc6hEncoder.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::bake::Bc6hEncoder;
using kay::bake::Bc6hImage;
using kay::math::Vec3;

namespace
{

[[nodiscard]] std::vector<std::byte> shaderNamed(const char* folder, const char* name)
{
    auto shader = kay::readBinaryFile(std::filesystem::path(folder) / name);
    REQUIRE(shader.has_value());
    return std::move(*shader);
}

// Numbers from 0 to 1, always the same.
class Random
{
public:
    [[nodiscard]] f32 next()
    {
        m_state = m_state * 747796405u + 2891336453u;
        return static_cast<f32>(m_state >> 8u) / 16777216.0f;
    }

private:
    u32 m_state = 1;
};

// Mirror of the push constants of texture_read_test.slang: 24 bytes.
struct TextureReadConstants
{
    u64 values = 0;
    u32 texture = 0;
    u32 level = 0;
    std::array<u32, 2> size{};
};

// A device with the encoder, and with a shader that reads back what the GPU decodes.
class Encoder
{
public:
    Encoder()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        m_device = kay::rhi::Device::create(desc);
        REQUIRE(m_device.has_value());
        m_encoder = Bc6hEncoder::create(*m_device, shaderNamed(KAY_SHADER_DIR, "bc6h_encoder.spv"));
        REQUIRE(m_encoder.has_value());
        const std::vector<std::byte> shader = shaderNamed(KAY_TEST_SHADER_DIR, "texture_read_test.spv");
        kay::rhi::ComputePipelineDesc pipeline;
        pipeline.shader = shader;
        pipeline.debugName = "test: read a texture";
        m_reader = m_device->createComputePipeline(pipeline);
        REQUIRE(m_reader.isValid());
    }

    [[nodiscard]] Bc6hImage encode(const std::vector<Vec3>& pixels, u32 width, u32 height,
                                   u32 modes = kay::bake::kAllBc6hModes)
    {
        std::optional<Bc6hImage> image = m_encoder->encode(pixels, width, height, modes);
        REQUIRE(image.has_value());
        REQUIRE(image->blocks.size() == pixels.size());
        REQUIRE(image->decoded.size() == pixels.size());
        return std::move(*image);
    }

    // The pixels of the blocks as the shaders read them.
    [[nodiscard]] std::vector<Vec3> sample(const std::vector<std::byte>& blocks, u32 width, u32 height)
    {
        kay::rhi::TextureDesc textureDesc;
        textureDesc.width = width;
        textureDesc.height = height;
        textureDesc.format = kay::rhi::Format::Bc6hUfloat;
        textureDesc.debugName = "test: light";
        const kay::rhi::TextureHandle texture = m_device->createTexture(textureDesc);
        REQUIRE(texture.isValid());
        REQUIRE(m_device->uploadTexture(texture, 0, blocks));
        std::vector<std::array<f32, 4>> texels(usize{width} * height);
        kay::rhi::BufferDesc bufferDesc;
        bufferDesc.size = std::span(texels).size_bytes();
        bufferDesc.debugName = "test: texels";
        const kay::rhi::BufferHandle buffer = m_device->createBuffer(bufferDesc);
        REQUIRE(buffer.isValid());
        TextureReadConstants constants;
        constants.values = m_device->bufferAddress(buffer);
        constants.texture = m_device->textureIndex(texture);
        constants.size = {width, height};
        REQUIRE(m_device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.bindPipeline(m_reader);
                commands.pushConstants(constants);
                commands.dispatch((width + 3) / 4, (height + 3) / 4, 1);
            }));
        REQUIRE(m_device->readBuffer(buffer, 0, std::as_writable_bytes(std::span(texels))));
        m_device->destroyBuffer(buffer);
        m_device->destroyTexture(texture);
        std::vector<Vec3> pixels;
        for (const std::array<f32, 4>& texel : texels)
        {
            pixels.emplace_back(texel[0], texel[1], texel[2]);
        }
        return pixels;
    }

    void checkNoMessages() const
    {
        CHECK(m_device->validationMessageCount() == 0u);
        CHECK(m_device->loaderMessageCount() == 0u);
    }

private:
    std::optional<kay::rhi::Device> m_device;
    std::optional<Bc6hEncoder> m_encoder;
    kay::rhi::PipelineHandle m_reader;
};

// What the compression has lost: the difference from `pixels`, as a part of the brightest channel of each.
struct Loss
{
    f64 average = 0.0;
    f64 largest = 0.0;
};

[[nodiscard]] Loss lossOf(const std::vector<Vec3>& decoded, const std::vector<Vec3>& pixels)
{
    Loss loss;
    for (usize i = 0; i < pixels.size(); ++i)
    {
        const Vec3 away = glm::abs(decoded[i] - pixels[i]);
        const f64 part = f64{glm::max(away.x, glm::max(away.y, away.z))} /
                         f64{glm::max(pixels[i].x, glm::max(pixels[i].y, pixels[i].z))};
        loss.average += part / static_cast<f64>(pixels.size());
        loss.largest = std::max(loss.largest, part);
    }
    return loss;
}

} // namespace

TEST_CASE("bake::Bc6hEncoder: the GPU reads from every mode the colors that the encoder says")
{
    Encoder encoder;
    // Blocks of every kind: from a hundredth of a lux to ten thousand, from nearly flat to random.
    constexpr u32 kSide = 48;
    std::vector<Vec3> pixels(usize{kSide} * kSide);
    Random random;
    for (u32 block = 0; block < kSide / 4 * (kSide / 4); ++block)
    {
        const Vec3 base =
            std::pow(10.0f, random.next() * 6.0f - 2.0f) * Vec3(random.next(), random.next(), 1.0f);
        const f32 spread = std::pow(10.0f, random.next() * 4.0f - 3.0f);
        for (u32 i = 0; i < 16; ++i)
        {
            const usize row = usize{block / (kSide / 4)} * 4 + i / 4;
            const usize column = usize{block % (kSide / 4)} * 4 + i % 4;
            const Vec3 noise(random.next(), random.next(), random.next());
            pixels[row * kSide + column] = base * glm::exp(spread * (noise - Vec3(0.5f)));
        }
    }
    for (u32 mode = 1; mode <= 14; ++mode)
    {
        CAPTURE(mode);
        const Bc6hImage image = encoder.encode(pixels, kSide, kSide, 1u << (mode - 1u));
        // The number of the mode, in the lowest bits of each block.
        constexpr std::array<u32, 14> kNumbers = {0, 1, 2, 6, 10, 14, 18, 22, 26, 30, 3, 7, 11, 15};
        bool isMode = true;
        for (usize i = 0; i < image.blocks.size(); i += 16)
        {
            const u32 number = std::to_integer<u32>(image.blocks[i]) & (mode <= 2 ? 3u : 31u);
            isMode = isMode && number == kNumbers[mode - 1];
        }
        CHECK(isMode);
        const std::vector<Vec3> sampled = encoder.sample(image.blocks, kSide, kSide);
        usize different = 0;
        for (usize i = 0; i < sampled.size(); ++i)
        {
            different += sampled[i] != image.decoded[i] ? 1u : 0u;
        }
        CHECK(different == 0u);
    }
    // All together they lose less than the best of them alone.
    const Loss all = lossOf(encoder.encode(pixels, kSide, kSide).decoded, pixels);
    const Loss simplest = lossOf(encoder.encode(pixels, kSide, kSide, 1u << 10u).decoded, pixels);
    MESSAGE("all the modes lose " << all.average << ", mode 11 alone " << simplest.average);
    CHECK(all.average < simplest.average);
    encoder.checkNoMessages();
}

TEST_CASE("bake::Bc6hEncoder: the light of a lamp loses little")
{
    Encoder encoder;
    // A warm lamp over a floor, the edge of a shadow across it, and a cold light all around.
    constexpr u32 kSide = 128;
    std::vector<Vec3> pixels;
    for (u32 y = 0; y < kSide; ++y)
    {
        for (u32 x = 0; x < kSide; ++x)
        {
            const Vec3 offset((static_cast<f32>(x) - 45.0f) / 20.0f, (static_cast<f32>(y) - 50.0f) / 20.0f,
                              1.0f);
            const f32 squared = glm::dot(offset, offset);
            const f32 shadow =
                glm::smoothstep(-2.0f, 2.0f, static_cast<f32>(x) - 0.4f * static_cast<f32>(y) - 30.0f);
            pixels.push_back(Vec3(1000.0f, 700.0f, 400.0f) * (1.0f - shadow) /
                                 (squared * std::sqrt(squared)) +
                             Vec3(0.5f, 0.7f, 1.0f));
        }
    }
    const Bc6hImage image = encoder.encode(pixels, kSide, kSide);
    CHECK((encoder.sample(image.blocks, kSide, kSide) == image.decoded));
    const Loss loss = lossOf(image.decoded, pixels);
    MESSAGE("lost on average " << loss.average << ", at most " << loss.largest);
    // The most is at the edge of the shadow, where the light grows a hundred times in four pixels: a curve,
    // and a block has two straight lines at most.
    CHECK(loss.average < 0.006);
    CHECK(loss.largest < 0.35);
    encoder.checkNoMessages();
}

TEST_CASE("bake::Bc6hEncoder: black stays black, and what the format cannot hold stops at its ends")
{
    Encoder encoder;
    std::vector<Vec3> pixels(4 * 16, Vec3(0.0f));
    std::fill_n(pixels.begin() + 16, 16, Vec3(-3.0f));
    std::fill_n(pixels.begin() + 32, 16, Vec3(1.0e6f));
    std::fill_n(pixels.begin() + 48, 16, Vec3(12.5f, 3.0f, 0.25f));
    // A column of four blocks.
    const Bc6hImage image = encoder.encode(pixels, 4, 16);
    for (usize i = 0; i < 16; ++i)
    {
        CAPTURE(i);
        REQUIRE((image.decoded[i] == Vec3(0.0f)));
        REQUIRE((image.decoded[16 + i] == Vec3(0.0f)));
        REQUIRE((image.decoded[32 + i] == Vec3(65504.0f)));
        REQUIRE(glm::distance(image.decoded[48 + i], pixels[48]) < 0.0125f);
    }
    CHECK(encoder.encode({}, 0, 0).blocks.empty());
    encoder.checkNoMessages();
}
