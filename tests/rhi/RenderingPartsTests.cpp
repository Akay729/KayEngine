// SPDX-License-Identifier: MIT
// Renderings recorded in parts (RenderingDesc::parts), each part by any thread: the image is that of the same
// draws recorded in order by one thread, whatever the order in which the parts are recorded. The shaders are
// tests/shaders/graph_test.slang. The validation layer checks what each part inherits from its rendering.
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::rhi::CommandList;
using kay::rhi::CullMode;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::GraphicsPipelineDesc;
using kay::rhi::LoadOp;
using kay::rhi::PipelineHandle;
using kay::rhi::RenderingDesc;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::PresentFixture;

constexpr u32 kSize = 64;
// More draws than parts, each over a piece of the one before: the image tells their order.
constexpr u32 kDraws = 200;

// Mirror of the push constants of tests/shaders/graph_test.slang: 40 bytes, scalar layout.
struct RectConstants
{
    std::array<f32, 4> color{};
    std::array<f32, 4> rect{-1.0f, -1.0f, 1.0f, 1.0f};
    u32 texture = 0;
    u32 padding = 0;
};
static_assert(sizeof(RectConstants) == 40);

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// The pipeline that draws a rectangle of one color.
[[nodiscard]] PipelineHandle createRectPipeline(Device& device, Format color, Format depth = {},
                                                u32 samples = 1)
{
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "graph_test.spv");
    REQUIRE(shader.has_value());
    GraphicsPipelineDesc desc;
    desc.shader = *shader;
    desc.vertexEntryPoint = "vsRect";
    desc.fragmentEntryPoint = "psRect";
    desc.colorFormats = {color};
    desc.depthFormat = depth;
    desc.depthTest = depth != Format::Undefined;
    desc.depthWrite = desc.depthTest;
    desc.samples = samples;
    desc.cullMode = CullMode::None;
    desc.debugName = "test: rectangle";
    const PipelineHandle pipeline = device.createGraphicsPipeline(desc);
    REQUIRE(pipeline.isValid());
    return pipeline;
}

[[nodiscard]] TextureHandle createTarget(Device& device, Format format, TextureUsage usage, u32 samples = 1)
{
    const TextureHandle texture =
        device.createTexture(TextureDesc{kSize, kSize, 1, format, usage, "test: target", samples});
    REQUIRE(texture.isValid());
    return texture;
}

// Records the rectangles from `begin` to `end`, of kDraws: they walk over the target in a way that makes each
// one cover some of those before, and all have different colors.
void drawRectangles(CommandList& commands, PipelineHandle pipeline, u32 begin, u32 end)
{
    commands.bindPipeline(pipeline);
    for (u32 i = begin; i < end; ++i)
    {
        RectConstants constants;
        constants.color = {static_cast<f32>(i % 16) / 15.0f, static_cast<f32>(i / 16) / 15.0f, 0.5f, 1.0f};
        const f32 x = -1.0f + 0.1f * static_cast<f32>((i * 7) % 16);
        const f32 y = -1.0f + 0.1f * static_cast<f32>((i * 3) % 16);
        constants.rect = {x, y, x + 0.5f, y + 0.5f};
        commands.pushConstants(constants);
        commands.draw(6);
    }
}

// Part `part` of `parts` of the rectangles, from beginPart to endPart.
void recordPart(const CommandList& commands, PipelineHandle pipeline, u32 part, u32 parts)
{
    CommandList list = commands.beginPart(part);
    list.beginDebugLabel("test: part");
    drawRectangles(list, pipeline, kDraws * part / parts, kDraws * (part + 1) / parts);
    list.endDebugLabel();
    list.endPart();
}

[[nodiscard]] RenderingDesc renderingInto(TextureHandle target, u32 parts)
{
    RenderingDesc desc;
    desc.colorTargets[0] = {target, LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f}, {}};
    desc.parts = parts;
    return desc;
}

// The pixels of the rectangles drawn into a new target by `record`, which begins and ends the rendering.
template <typename Record>
[[nodiscard]] std::vector<std::byte> pixelsOf(Device& device, const Record& record)
{
    const TextureHandle target =
        createTarget(device, Format::Rgba8Unorm, TextureUsage::ColorAttachment | TextureUsage::CopySource);
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            commands.transition(target, TextureState::ColorAttachment);
            record(commands, target);
        }));
    std::optional<std::vector<std::byte>> pixels = device.readTexture(target, 0);
    REQUIRE(pixels.has_value());
    device.destroyTexture(target);
    return std::move(*pixels);
}

[[nodiscard]] std::vector<std::byte> pixelsInOrder(Device& device, PipelineHandle pipeline)
{
    return pixelsOf(device,
                    [pipeline](CommandList& commands, TextureHandle target)
                    {
                        commands.beginRendering(renderingInto(target, 0));
                        drawRectangles(commands, pipeline, 0, kDraws);
                        commands.endRendering();
                    });
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

} // namespace

TEST_CASE("rhi::CommandList: the parts of a rendering run in the order of their numbers")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const PipelineHandle pipeline = createRectPipeline(*device, Format::Rgba8Unorm);
    const std::vector<std::byte> expected = pixelsInOrder(*device, pipeline);

    // Recorded from the last to the first, on this thread.
    for (const u32 parts : {1u, 2u, 7u, kay::rhi::kMaxRenderingParts})
    {
        CAPTURE(parts);
        const std::vector<std::byte> pixels =
            pixelsOf(*device,
                     [pipeline, parts](CommandList& commands, TextureHandle target)
                     {
                         commands.beginRendering(renderingInto(target, parts));
                         for (u32 part = parts; part > 0; --part)
                         {
                             recordPart(commands, pipeline, part - 1, parts);
                         }
                         commands.endRendering();
                     });
        CHECK(pixels == expected);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: the parts of a rendering are recorded by several threads at once")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const PipelineHandle pipeline = createRectPipeline(*device, Format::Rgba8Unorm);
    const std::vector<std::byte> expected = pixelsInOrder(*device, pipeline);

    SUBCASE("a thread for each part")
    {
        constexpr u32 kParts = 8;
        const std::vector<std::byte> pixels =
            pixelsOf(*device,
                     [pipeline](CommandList& commands, TextureHandle target)
                     {
                         commands.beginRendering(renderingInto(target, kParts));
                         std::vector<std::thread> threads;
                         for (u32 part = 0; part < kParts; ++part)
                         {
                             threads.emplace_back([&commands, pipeline, part]
                                                  { recordPart(commands, pipeline, part, kParts); });
                         }
                         for (std::thread& thread : threads)
                         {
                             thread.join();
                         }
                         commands.endRendering();
                     });
        CHECK(pixels == expected);
    }
    SUBCASE("the job system, many times")
    {
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 4;
        std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        constexpr u32 kParts = 16;
        for (u32 run = 0; run < 20; ++run)
        {
            CAPTURE(run);
            const std::vector<std::byte> pixels =
                pixelsOf(*device,
                         [pipeline, &jobs](CommandList& commands, TextureHandle target)
                         {
                             commands.beginRendering(renderingInto(target, kParts));
                             jobs->parallelFor(kParts, 1,
                                               [&](u32 begin, u32 end, u32 /*thread*/)
                                               {
                                                   for (u32 part = begin; part < end; ++part)
                                                   {
                                                       recordPart(commands, pipeline, part, kParts);
                                                   }
                                               });
                             commands.endRendering();
                         });
            REQUIRE(pixels == expected);
        }
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a part starts with the whole targets, whatever the others set")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const PipelineHandle pipeline = createRectPipeline(*device, Format::Rgba8Unorm);
    const std::vector<std::byte> pixels = pixelsOf(*device,
                                                   [pipeline](CommandList& commands, TextureHandle target)
                                                   {
                                                       RectConstants constants;
                                                       commands.beginRendering(renderingInto(target, 2));
                                                       CommandList first = commands.beginPart(0);
                                                       first.setScissor(0, 0, 8, 8);
                                                       first.bindPipeline(pipeline);
                                                       constants.color = {1.0f, 0.0f, 0.0f, 1.0f};
                                                       first.pushConstants(constants);
                                                       first.draw(6);
                                                       first.endPart();
                                                       CommandList second = commands.beginPart(1);
                                                       second.bindPipeline(pipeline);
                                                       constants.color = {0.0f, 1.0f, 0.0f, 1.0f};
                                                       second.pushConstants(constants);
                                                       second.draw(6);
                                                       second.endPart();
                                                       commands.endRendering();
                                                   });
    // The second part covers everything, the corners outside the scissor of the first included.
    bool green = true;
    for (kay::usize i = 0; i < pixels.size(); i += 4)
    {
        green = green && pixels[i] == std::byte{0} && pixels[i + 1] == std::byte{255};
    }
    CHECK(green);
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a rendering into the corner of its target leaves the rest as it is")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const PipelineHandle pipeline = createRectPipeline(*device, Format::Rgba8Unorm);
    constexpr u32 kWidth = kSize / 2;
    constexpr u32 kHeight = kSize / 4;
    for (const u32 parts : {0u, 2u})
    {
        CAPTURE(parts);
        const std::vector<std::byte> pixels =
            pixelsOf(*device,
                     [pipeline, parts](CommandList& commands, TextureHandle target)
                     {
                         RenderingDesc whole = renderingInto(target, 0);
                         whole.colorTargets[0].clearColor = {0.0f, 0.0f, 1.0f, 1.0f};
                         commands.beginRendering(whole);
                         commands.endRendering();
                         commands.transition(target, TextureState::ColorAttachment);
                         // Clears the corner to red, and draws green over its left half: the viewport is the
                         // corner too.
                         RenderingDesc corner = renderingInto(target, parts);
                         corner.colorTargets[0].clearColor = {1.0f, 0.0f, 0.0f, 1.0f};
                         corner.width = kWidth;
                         corner.height = kHeight;
                         const auto draw = [pipeline](CommandList& list)
                         {
                             RectConstants constants;
                             constants.color = {0.0f, 1.0f, 0.0f, 1.0f};
                             constants.rect = {-1.0f, -1.0f, 0.0f, 1.0f};
                             list.bindPipeline(pipeline);
                             list.pushConstants(constants);
                             list.draw(6);
                         };
                         commands.beginRendering(corner);
                         if (parts == 0)
                         {
                             draw(commands);
                         }
                         for (u32 part = 0; part < parts; ++part)
                         {
                             CommandList list = commands.beginPart(part);
                             draw(list);
                             list.endPart();
                         }
                         commands.endRendering();
                     });
        u32 wrong = 0;
        for (u32 y = 0; y < kSize; ++y)
        {
            for (u32 x = 0; x < kSize; ++x)
            {
                // The channel that is full: red, green or blue.
                const kay::usize expected = x >= kWidth || y >= kHeight ? 2 : (x < kWidth / 2 ? 1 : 0);
                for (kay::usize channel = 0; channel < 3; ++channel)
                {
                    const std::byte value = pixels[(kay::usize{y} * kSize + x) * 4 + channel];
                    wrong += value == std::byte{channel == expected ? kay::u8{255} : kay::u8{0}} ? 0u : 1u;
                }
            }
        }
        CHECK(wrong == 0u);
    }
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: a part draws into multisampled targets with depth and a resolve")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const PipelineHandle pipeline =
        createRectPipeline(*device, Format::Rgba8Unorm, Format::D32Float, /*samples=*/4);
    const TextureHandle color =
        createTarget(*device, Format::Rgba8Unorm, TextureUsage::ColorAttachment, /*samples=*/4);
    const TextureHandle depth =
        createTarget(*device, Format::D32Float, TextureUsage::DepthAttachment, /*samples=*/4);
    const auto draw = [&](u32 parts)
    {
        return pixelsOf(*device,
                        [&](CommandList& commands, TextureHandle target)
                        {
                            commands.transition(color, TextureState::ColorAttachment);
                            commands.transition(depth, TextureState::DepthAttachment);
                            RenderingDesc desc = renderingInto(color, parts);
                            desc.colorTargets[0].resolve = target;
                            desc.depthTarget.texture = depth;
                            commands.beginRendering(desc);
                            if (parts == 0)
                            {
                                drawRectangles(commands, pipeline, 0, kDraws);
                            }
                            for (u32 part = 0; part < parts; ++part)
                            {
                                recordPart(commands, pipeline, part, parts);
                            }
                            commands.endRendering();
                        });
    };
    CHECK(draw(3) == draw(0));
    checkNoMessages(*device);
}

TEST_CASE("rhi::CommandList: renderings in parts in many frames, between timers, markers and other draws")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    const PipelineHandle pipeline = createRectPipeline(device, device.backbufferFormat());
    // The number of parts changes from frame to frame: the command buffers of the earlier frames come back.
    for (u32 frame = 0; frame < 12; ++frame)
    {
        REQUIRE(fixture.beginFrame());
        CommandList commands = device.commandList();
        for (const u32 parts : {1u + frame % 5u, 3u})
        {
            commands.beginDebugLabel("test: parts");
            commands.beginMarker("Parts");
            commands.beginTimer("Parts");
            commands.beginRendering(renderingInto(device.backbuffer(), parts));
            for (u32 part = 0; part < parts; ++part)
            {
                recordPart(commands, pipeline, part, parts);
            }
            commands.endRendering();
            commands.endTimer();
            commands.endMarker();
            commands.endDebugLabel();
            // The list that ran the parts has forgotten its pipeline and the bindless set: it binds them
            // again.
            RenderingDesc after = renderingInto(device.backbuffer(), 0);
            after.colorTargets[0].load = LoadOp::Load;
            commands.beginRendering(after);
            drawRectangles(commands, pipeline, 0, 2);
            commands.endRendering();
        }
        device.endFrame();
    }
    device.waitIdle();
    checkNoMessages(device);
}
