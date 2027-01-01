// SPDX-License-Identifier: MIT
// The cubemaps (TextureDesc::cube): each texel holds the direction that it shows, and the shaders find it
// there.
#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"
#include "kay/rhi/Bindless.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::f32;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::math::cubeDirection;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::rhi::BufferHandle;
using kay::rhi::Device;
using kay::rhi::kCubeFaces;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;

constexpr u32 kSide = 8;
constexpr u32 kLevels = 4;

// Mirror of the push constants of cube_read_test.slang: 32 bytes.
struct CubeReadConstants
{
    u64 directions = 0;
    u64 values = 0;
    u32 count = 0;
    u32 texture = 0;
    u32 sampler = 0;
    f32 level = 0.0f;
};
static_assert(sizeof(CubeReadConstants) == 32);

using Texel = std::array<u16, 4>; // half floats

[[nodiscard]] TextureDesc cubeDesc()
{
    TextureDesc desc;
    desc.width = kSide;
    desc.height = kSide;
    desc.mipLevels = kLevels;
    desc.format = kay::rhi::Format::Rgba16Float;
    desc.cube = true;
    desc.debugName = "test: cubemap";
    return desc;
}

// The texels of a level, a face after the other: where each looks, and the number of the level.
[[nodiscard]] std::vector<Texel> levelTexels(u32 level)
{
    const u32 side = kSide >> level;
    std::vector<Texel> texels;
    for (u32 face = 0; face < kCubeFaces; ++face)
    {
        for (u32 i = 0; i < side * side; ++i)
        {
            const Vec3 direction =
                cubeDirection(face, (static_cast<f32>(i % side) + 0.5f) / static_cast<f32>(side),
                              (static_cast<f32>(i / side) + 0.5f) / static_cast<f32>(side));
            texels.push_back({kay::math::floatToHalf(direction.x), kay::math::floatToHalf(direction.y),
                              kay::math::floatToHalf(direction.z),
                              kay::math::floatToHalf(static_cast<f32>(level))});
        }
    }
    return texels;
}

struct CubeFixture
{
    std::optional<Device> device;
    PipelineHandle pipeline;

    explicit CubeFixture(u64 uploadBytesPerFrame = 0)
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        if (uploadBytesPerFrame > 0)
        {
            desc.uploadBytesPerFrame = uploadBytesPerFrame;
        }
        device = Device::create(desc);
        REQUIRE(device.has_value());
        const auto shader =
            kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "cube_read_test.spv");
        REQUIRE(shader.has_value());
        kay::rhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.shader = *shader;
        pipelineDesc.debugName = "test: read a cubemap";
        pipeline = device->createComputePipeline(pipelineDesc);
        REQUIRE(pipeline.isValid());
    }

    // What the shaders read from `texture` toward each of `directions`.
    [[nodiscard]] std::vector<Vec4> read(TextureHandle texture, const std::vector<Vec3>& directions,
                                         u32 sampler, f32 level)
    {
        kay::rhi::BufferDesc bufferDesc;
        bufferDesc.size = directions.size() * sizeof(Vec3);
        bufferDesc.debugName = "test: directions";
        const BufferHandle input = device->createBuffer(bufferDesc);
        bufferDesc.size = directions.size() * sizeof(Vec4);
        bufferDesc.debugName = "test: values";
        const BufferHandle output = device->createBuffer(bufferDesc);
        REQUIRE(input.isValid());
        REQUIRE(output.isValid());
        REQUIRE(device->uploadBuffer(input, 0, std::as_bytes(std::span(directions))));
        CubeReadConstants constants;
        constants.directions = device->bufferAddress(input);
        constants.values = device->bufferAddress(output);
        constants.count = static_cast<u32>(directions.size());
        constants.texture = device->textureIndex(texture);
        constants.sampler = sampler;
        constants.level = level;
        device->flushUploads();
        REQUIRE(device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.dispatch((constants.count + 63) / 64);
            }));
        std::vector<Vec4> values(directions.size());
        REQUIRE(device->readBuffer(output, 0, std::as_writable_bytes(std::span(values))));
        device->destroyBuffer(input);
        device->destroyBuffer(output);
        return values;
    }

    // Every texel of every level is in the direction that it holds.
    void check(TextureHandle texture)
    {
        for (u32 level = 0; level < kLevels; ++level)
        {
            CAPTURE(level);
            std::vector<Vec3> directions;
            for (const Texel& texel : levelTexels(level))
            {
                directions.emplace_back(kay::math::halfToFloat(texel[0]), kay::math::halfToFloat(texel[1]),
                                        kay::math::halfToFloat(texel[2]));
            }
            const std::vector<Vec4> values =
                read(texture, directions, kay::rhi::kSamplerNearestClamp, static_cast<f32>(level));
            for (usize i = 0; i < values.size(); ++i)
            {
                CAPTURE(i);
                CHECK(glm::distance(Vec3(values[i]), directions[i]) < 1e-3f);
                CHECK(values[i].w == static_cast<f32>(level));
            }
        }
    }
};

} // namespace

TEST_CASE("rhi::Device: the texels of a cubemap are in the directions of math::cubeDirection")
{
    CubeFixture fixture;
    Device& device = *fixture.device;
    const TextureHandle texture = device.createTexture(cubeDesc());
    REQUIRE(texture.isValid());
    for (u32 level = 0; level < kLevels; ++level)
    {
        const auto texels = levelTexels(level);
        REQUIRE(device.uploadTexture(texture, level, std::as_bytes(std::span(texels))));
    }
    fixture.check(texture);

    // The filter goes across the edges: halfway between two faces there is the mean of their texels.
    const std::vector<Vec4> edge =
        fixture.read(texture, {glm::normalize(Vec3(1.0f, 0.06f, 1.0f))}, kay::rhi::kSamplerLinearClamp, 0.0f);
    CHECK(edge[0].x == doctest::Approx(edge[0].z).epsilon(0.01));
    CHECK(edge[0].x == doctest::Approx(0.7).epsilon(0.02));
    device.destroyTexture(texture);
    CHECK(device.validationMessageCount() == 0);
}

TEST_CASE("rhi::Device: a cubemap that comes a few rows at a time is the same")
{
    // Fewer bytes than a face: each copy stops where its face ends.
    CubeFixture fixture(kSide * sizeof(Texel) * 3);
    Device& device = *fixture.device;
    const TextureHandle texture = device.createTexture(cubeDesc());
    REQUIRE(texture.isValid());
    const auto texels = std::make_shared<std::vector<std::vector<Texel>>>();
    std::vector<std::span<const std::byte>> levels;
    for (u32 level = 0; level < kLevels; ++level)
    {
        texels->push_back(levelTexels(level));
    }
    for (const std::vector<Texel>& level : *texels)
    {
        levels.push_back(std::as_bytes(std::span(level)));
    }
    const kay::rhi::UploadTicket ticket = device.uploadTextureAsync(texture, levels, texels);
    REQUIRE(ticket.isValid());
    u32 updates = 0;
    while (!device.isUploadComplete(ticket) && updates < 1000)
    {
        device.updateUploads();
        ++updates;
    }
    device.waitForUploads();
    CHECK(device.isUploadComplete(ticket));
    fixture.check(texture);
    CHECK(device.validationMessageCount() == 0);
}

TEST_CASE("rhi::Device: a cubemap has square faces, and nothing draws into it")
{
    CubeFixture fixture;
    Device& device = *fixture.device;
    const kay::tests::ExpectedErrors expectedErrors;
    TextureDesc desc = cubeDesc();
    desc.height = kSide * 2;
    CHECK_FALSE(device.createTexture(desc).isValid());
    desc = cubeDesc();
    desc.mipLevels = 1;
    desc.usage = kay::rhi::TextureUsage::Sampled | kay::rhi::TextureUsage::ColorAttachment;
    CHECK_FALSE(device.createTexture(desc).isValid());
    // The levels are as large as the six faces.
    const TextureHandle texture = device.createTexture(cubeDesc());
    REQUIRE(texture.isValid());
    CHECK_FALSE(device.uploadTexture(texture, 0, std::vector<std::byte>(usize{kSide} * kSide * 8)));
    CHECK(device.validationMessageCount() == 0);
}
