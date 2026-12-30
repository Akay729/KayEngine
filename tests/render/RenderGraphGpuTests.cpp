// SPDX-License-Identifier: MIT
// Render graphs executed on the GPU: without a window through Device::submitImmediate, and in frames with the
// window of PresentFixture.h. They need a Vulkan 1.3 driver; a software one (Mesa's llvmpipe) is enough. The
// validation layer checks the barriers the graph records, synchronization included. The shaders are
// tests/shaders/graph_test.slang.
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "rhi/PresentFixture.h"

#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::render::TransientTextureDesc;
using kay::rhi::CommandList;
using kay::rhi::ComputePipelineDesc;
using kay::rhi::CullMode;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::FrameTimings;
using kay::rhi::GraphicsPipelineDesc;
using kay::rhi::LoadOp;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::PresentFixture;

constexpr u32 kSize = 64;

// Mirror of the push constants of tests/shaders/graph_test.slang: 40 bytes, scalar layout.
struct GraphConstants
{
    std::array<f32, 4> color{};
    std::array<f32, 4> rect{-1.0f, -1.0f, 1.0f, 1.0f};
    u32 texture = 0;
    u32 padding = 0;
};
static_assert(sizeof(GraphConstants) == 40);

struct Rgba8
{
    u8 r = 0;
    u8 g = 0;
    u8 b = 0;
    u8 a = 0;
    friend bool operator==(const Rgba8&, const Rgba8&) = default;
};

// Colors whose 8-bit values come out exact, also after a trip through 16-bit floats.
constexpr std::array<f32, 4> kFillColor = {0.2f, 0.4f, 0.6f, 1.0f};
constexpr Rgba8 kFillPixel{51, 102, 153, 255};
constexpr std::array<f32, 4> kRectColor = {0.8f, 0.2f, 0.4f, 1.0f};
constexpr Rgba8 kRectPixel{204, 51, 102, 255};

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

[[nodiscard]] std::vector<std::byte> readTestShader(const char* name)
{
    std::optional<std::vector<std::byte>> bytes =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / name);
    return bytes.value_or(std::vector<std::byte>{});
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// The pipelines of graph_test.slang, drawing into Rgba8Unorm targets.
struct GraphPipelines
{
    PipelineHandle fill;
    PipelineHandle copy;
    PipelineHandle rect;
};

[[nodiscard]] GraphPipelines createPipelines(Device& device, std::span<const std::byte> shader)
{
    GraphPipelines pipelines;
    ComputePipelineDesc fill;
    fill.shader = shader;
    fill.entryPoint = "csFill";
    fill.debugName = "test: fill";
    pipelines.fill = device.createComputePipeline(fill);

    GraphicsPipelineDesc copy;
    copy.shader = shader;
    copy.vertexEntryPoint = "vsFullscreen";
    copy.fragmentEntryPoint = "psCopy";
    copy.colorFormats = {Format::Rgba8Unorm};
    copy.cullMode = CullMode::None;
    copy.debugName = "test: copy";
    pipelines.copy = device.createGraphicsPipeline(copy);

    GraphicsPipelineDesc rect = copy;
    rect.vertexEntryPoint = "vsRect";
    rect.fragmentEntryPoint = "psRect";
    rect.debugName = "test: rectangle";
    pipelines.rect = device.createGraphicsPipeline(rect);
    return pipelines;
}

} // namespace

TEST_CASE("render::RenderGraph: a compute pass, a copy and a rectangle drawn over it give the right pixels")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readTestShader("graph_test.spv");
    REQUIRE_FALSE(shader.empty());
    const GraphPipelines pipelines = createPipelines(*device, shader);
    REQUIRE(pipelines.fill.isValid());
    REQUIRE(pipelines.copy.isValid());
    REQUIRE(pipelines.rect.isValid());
    const TextureHandle output = device->createTexture(
        TextureDesc{kSize, kSize, 1, Format::Rgba8Unorm,
                    TextureUsage::ColorAttachment | TextureUsage::CopySource, "test: graph output", 1});
    REQUIRE(output.isValid());

    // The pool goes before the device, which is declared first.
    TexturePool pool(*device);
    RenderGraph graph;
    const GraphTexture filled =
        graph.createTexture(TransientTextureDesc{kSize, kSize, Format::Rgba16Float, {}, "test: filled", 1});
    const GraphTexture target = graph.importTexture(output, TextureState::ColorAttachment, "test: output");
    graph.addPass("Fill").write(filled).execute(
        [&](CommandList& commands)
        {
            GraphConstants constants;
            constants.color = kFillColor;
            constants.texture = device->textureIndex(graph.texture(filled));
            commands.bindPipeline(pipelines.fill);
            commands.pushConstants(constants);
            commands.dispatch(kSize / 8, kSize / 8);
        });
    graph.addPass("Copy")
        .read(filled)
        .colorAttachment(target, LoadOp::DontCare)
        .execute(
            [&](CommandList& commands)
            {
                GraphConstants constants;
                constants.texture = device->textureIndex(graph.texture(filled));
                commands.bindPipeline(pipelines.copy);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    graph.addPass("Rectangle")
        .colorAttachment(target, LoadOp::Load)
        .execute(
            [&](CommandList& commands)
            {
                GraphConstants constants;
                constants.color = kRectColor;
                constants.rect = {-0.5f, -0.5f, 0.5f, 0.5f};
                commands.bindPipeline(pipelines.rect);
                commands.pushConstants(constants);
                commands.draw(6);
            });

    bool executed = false;
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            // A new texture has undefined contents: it must enter the state it is imported in.
            CHECK_FALSE(commands.textureState(output).has_value());
            commands.transition(output, TextureState::ColorAttachment);
            executed = graph.execute(pool, commands);
            CHECK(commands.textureState(output) == TextureState::ColorAttachment);
        }));
    REQUIRE(executed);
    CHECK(graph.textureUsage(filled) == (TextureUsage::Storage | TextureUsage::Sampled));
    CHECK(pool.textureCount() == 1u);

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(output, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kSize} * kSize * 4);
    // The rectangle covers the pixels from 16 to 47 on both axes; the copy of the fill is everywhere else.
    u32 wrongPixels = 0;
    std::string firstWrong;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const usize offset = (usize{y} * kSize + x) * 4;
            const Rgba8 actual{
                std::to_integer<u8>((*pixels)[offset]), std::to_integer<u8>((*pixels)[offset + 1]),
                std::to_integer<u8>((*pixels)[offset + 2]), std::to_integer<u8>((*pixels)[offset + 3])};
            const bool inside = x >= 16 && x < 48 && y >= 16 && y < 48;
            if (actual != (inside ? kRectPixel : kFillPixel))
            {
                if (wrongPixels == 0)
                {
                    firstWrong = std::to_string(x) + "," + std::to_string(y);
                }
                ++wrongPixels;
            }
        }
    }
    INFO("first wrong pixel: ", firstWrong);
    CHECK(wrongPixels == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::RenderGraph: an imported texture without a state enters it before the passes")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readTestShader("graph_test.spv");
    REQUIRE_FALSE(shader.empty());
    const GraphPipelines pipelines = createPipelines(*device, shader);
    REQUIRE(pipelines.rect.isValid());
    // Like the history of the TAA: created during a frame, imported as readable by shaders, written whole.
    const TextureHandle created = device->createTexture(
        TextureDesc{kSize, kSize, 1, Format::Rgba8Unorm,
                    TextureUsage::ColorAttachment | TextureUsage::Sampled | TextureUsage::CopySource,
                    "test: new texture", 1});
    REQUIRE(created.isValid());

    TexturePool pool(*device);
    RenderGraph graph;
    const GraphTexture texture = graph.importTexture(created, TextureState::ShaderRead, "test: new texture");
    graph.addPass("Rectangle")
        .colorAttachment(texture, LoadOp::DontCare)
        .execute(
            [&](CommandList& commands)
            {
                GraphConstants constants;
                constants.color = kRectColor;
                commands.bindPipeline(pipelines.rect);
                commands.pushConstants(constants);
                commands.draw(6);
            });
    bool executed = false;
    REQUIRE(device->submitImmediate(
        [&](CommandList& commands)
        {
            CHECK_FALSE(commands.textureState(created).has_value());
            executed = graph.execute(pool, commands);
            CHECK(commands.textureState(created) == TextureState::ShaderRead);
        }));
    REQUIRE(executed);

    const std::optional<std::vector<std::byte>> pixels = device->readTexture(created, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kSize} * kSize * 4);
    u32 wrongPixels = 0;
    for (usize offset = 0; offset < pixels->size(); offset += 4)
    {
        const Rgba8 actual{std::to_integer<u8>((*pixels)[offset]), std::to_integer<u8>((*pixels)[offset + 1]),
                           std::to_integer<u8>((*pixels)[offset + 2]),
                           std::to_integer<u8>((*pixels)[offset + 3])};
        wrongPixels += actual == kRectPixel ? 0u : 1u;
    }
    CHECK(wrongPixels == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::RenderGraph: the draws split between threads give the image of one thread")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    const std::vector<std::byte> shader = readTestShader("graph_test.spv");
    REQUIRE_FALSE(shader.empty());
    const GraphPipelines pipelines = createPipelines(*device, shader);
    REQUIRE(pipelines.rect.isValid());
    const TextureHandle output = device->createTexture(
        TextureDesc{kSize, kSize, 1, Format::Rgba8Unorm,
                    TextureUsage::ColorAttachment | TextureUsage::CopySource, "test: graph output", 1});
    REQUIRE(output.isValid());

    // Two passes of overlapping rectangles, the second over the first. `slowParts`: the parts with the lowest
    // numbers take the longest to record, so they finish last.
    constexpr u32 kDraws = 100;
    TexturePool pool(*device);
    RenderGraph graph;
    const auto draw = [&](kay::JobSystem* jobs, u32 minDrawsPerPart, bool slowParts)
    {
        graph.clear();
        const GraphTexture target =
            graph.importTexture(output, TextureState::ColorAttachment, "test: output");
        for (u32 pass = 0; pass < 2; ++pass)
        {
            graph.addPass(pass == 0 ? "First" : "Second")
                .colorAttachment(target, pass == 0 ? LoadOp::Clear : LoadOp::Load)
                .executeDraws(kDraws,
                              [&pipelines, pass, slowParts](CommandList& commands, u32 begin, u32 end)
                              {
                                  if (slowParts)
                                  {
                                      std::this_thread::sleep_for(
                                          std::chrono::microseconds(20 * (kDraws - begin)));
                                  }
                                  commands.bindPipeline(pipelines.rect);
                                  for (u32 i = begin; i < end; ++i)
                                  {
                                      GraphConstants constants;
                                      constants.color = {static_cast<f32>(i) / 255.0f, static_cast<f32>(pass),
                                                         0.0f, 1.0f};
                                      const f32 x = -1.0f + 0.1f * static_cast<f32>((i * 7) % 16);
                                      const f32 y = -1.0f + 0.1f * static_cast<f32>((i * 3 + pass) % 16);
                                      constants.rect = {x, y, x + 0.4f, y + 0.4f};
                                      commands.pushConstants(constants);
                                      commands.draw(6);
                                  }
                              });
        }
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(output, TextureState::ColorAttachment);
                executed = graph.execute(pool, commands, {jobs, minDrawsPerPart});
            }));
        REQUIRE(executed);
        std::optional<std::vector<std::byte>> pixels = device->readTexture(output, 0);
        REQUIRE(pixels.has_value());
        return std::move(*pixels);
    };

    const std::vector<std::byte> expected = draw(nullptr, 1, false);
    CHECK(graph.passParts(0) == 1u);
    {
        kay::JobSystemDesc desc;
        desc.threadCount = 1;
        std::optional<kay::JobSystem> one = kay::JobSystem::create(desc);
        REQUIRE(one.has_value());
        CHECK(draw(&*one, 1, false) == expected);
        CHECK(graph.passParts(0) == 1u); // nobody to share the draws with
    }
    kay::JobSystemDesc desc;
    desc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    // A part for each thread at most, and none with fewer draws than asked for.
    for (const auto& [minDrawsPerPart, parts] :
         {std::array{0u, 4u}, std::array{1u, 4u}, std::array{25u, 4u}, std::array{26u, 3u},
          std::array{50u, 2u}, std::array{51u, 1u}, std::array{1000u, 1u}})
    {
        CAPTURE(minDrawsPerPart);
        CHECK(draw(&*jobs, minDrawsPerPart, false) == expected);
        CHECK(graph.passParts(0) == parts);
        CHECK(graph.passParts(1) == parts);
    }
    for (u32 run = 0; run < 5; ++run)
    {
        CHECK(draw(&*jobs, 1, true) == expected);
    }
    checkNoMessages(*device);
}

TEST_CASE("render::TexturePool reuses textures between executions and destroys the idle ones")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    TexturePool pool(*device);
    RenderGraph graph;

    // Executes a graph with one pass per name, which clears a temporary texture of that name; returns the
    // textures the pool gave, in the order of the names.
    const auto run = [&](u32 size, std::initializer_list<const char*> names)
    {
        graph.clear();
        std::vector<GraphTexture> textures;
        for (const char* name : names)
        {
            const GraphTexture texture =
                graph.createTexture(TransientTextureDesc{size, size, Format::Rgba8Unorm, {}, name, 1});
            graph.addPass(name).colorAttachment(texture, LoadOp::Clear);
            textures.push_back(texture);
        }
        bool executed = false;
        const bool submitted =
            device->submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); });
        std::vector<TextureHandle> handles;
        if (submitted && executed)
        {
            for (const GraphTexture texture : textures)
            {
                handles.push_back(graph.texture(texture));
            }
        }
        return handles;
    };

    // Executions 1 and 2: the second reuses the texture of the first.
    const std::vector<TextureHandle> first = run(64, {"A"});
    REQUIRE(first.size() == 1);
    CHECK(run(64, {"A"}) == first);
    CHECK(pool.textureCount() == 1u);
    CHECK(pool.pixelBytes() == 64u * 64u * 4u);

    // Execution 3: another size needs another texture, and the old one stays for now.
    const std::vector<TextureHandle> smaller = run(32, {"A"});
    REQUIRE(smaller.size() == 1);
    CHECK(smaller[0] != first[0]);
    CHECK(pool.textureCount() == 2u);

    // Execution 4: two temporary textures in one execution get two textures.
    const std::vector<TextureHandle> pair = run(32, {"A", "B"});
    REQUIRE(pair.size() == 2);
    CHECK(pair[0] == smaller[0]);
    CHECK(pair[1] != pair[0]);
    CHECK(pool.textureCount() == 3u);
    CHECK(pool.pixelBytes() == (64u * 64u + 2u * 32u * 32u) * 4u);
    CHECK(device->isAlive(first[0]));

    // Execution 5: each name finds its own texture again, in any order. It is the third execution in a row
    // without the texture of size 64, which goes.
    const std::vector<TextureHandle> swapped = run(32, {"B", "A"});
    REQUIRE(swapped.size() == 2);
    CHECK(swapped[0] == pair[1]);
    CHECK(swapped[1] == pair[0]);
    CHECK(pool.textureCount() == 2u);
    CHECK_FALSE(device->isAlive(first[0]));
    checkNoMessages(*device);
}

TEST_CASE("render::RenderGraph: execute measures the CPU time of each pass")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    TexturePool pool(*device);
    RenderGraph graph;

    const GraphTexture texture =
        graph.createTexture(TransientTextureDesc{kSize, kSize, Format::Rgba8Unorm, {}, "Texture", 1});
    graph.addPass("Clear").colorAttachment(texture, LoadOp::Clear);
    // The CPU time of a pass includes its function.
    constexpr auto kPause = std::chrono::milliseconds(5);
    graph.addPass("Slow")
        .colorAttachment(texture, LoadOp::Load)
        .execute([kPause](CommandList&) { std::this_thread::sleep_for(kPause); });
    REQUIRE(graph.passCount() == 2u);
    CHECK(graph.passName(0) == "Clear");
    CHECK(graph.passName(1) == "Slow");
    CHECK(graph.passCpuMilliseconds(0) == 0.0);
    CHECK(graph.passCpuMilliseconds(1) == 0.0);

    bool executed = false;
    REQUIRE(
        device->submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
    REQUIRE(executed);
    CHECK(graph.passCpuMilliseconds(0) > 0.0);
    CHECK(graph.passCpuMilliseconds(1) >= 5.0);
    checkNoMessages(*device);
}

TEST_CASE("render::RenderGraph: in a frame, every pass has a GPU marker with its name")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;

    REQUIRE(fixture.beginFrame());
    const GraphTexture backbuffer =
        graph.importTexture(device.backbuffer(), TextureState::ColorAttachment, "Backbuffer");
    graph.addPass("Clear").colorAttachment(backbuffer, LoadOp::Clear, {0.1f, 0.2f, 0.3f, 1.0f});
    graph.addPass("Load").colorAttachment(backbuffer, LoadOp::Load);
    CommandList commands = device.commandList();
    const bool executed = graph.execute(pool, commands);
    device.endFrame();
    REQUIRE(executed);
    device.waitIdle();

    const std::vector<kay::rhi::FrameProgress> frames = device.gpuProgress();
    if (frames.empty())
    {
        // No markers here, or none that can be read now (tests/rhi/MarkerTests.cpp).
        MESSAGE("no GPU markers to read on " << device.gpuInfo().name);
        return;
    }
    REQUIRE(frames.size() == 1u);
    CHECK(toString(frames[0]) == "frame 1: finished Clear, Load");
    checkNoMessages(device);
}

TEST_CASE("render::RenderGraph: in a frame, every pass has a GPU timer with its name")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;

    // The times of a frame arrive a few frames later: render until the times of a frame with the graph show
    // up.
    bool timed = false;
    u32 drawn = 0;
    for (u32 attempt = 0; attempt < 200 && !timed; ++attempt)
    {
        if (!fixture.beginFrame())
        {
            continue;
        }
        graph.clear();
        const GraphTexture backbuffer =
            graph.importTexture(device.backbuffer(), TextureState::ColorAttachment, "Backbuffer");
        const GraphTexture scratch =
            graph.createTexture(TransientTextureDesc{kSize, kSize, Format::Rgba8Unorm, {}, "Scratch", 1});
        graph.addPass("Clear").colorAttachment(backbuffer, LoadOp::Clear, {0.1f, 0.2f, 0.3f, 1.0f});
        graph.addPass("Scratch").colorAttachment(scratch, LoadOp::Clear);
        graph.addPass("Load").colorAttachment(backbuffer, LoadOp::Load);
        CommandList commands = device.commandList();
        const bool executed = graph.execute(pool, commands);
        device.endFrame();
        REQUIRE(executed);
        ++drawn;

        const FrameTimings& timings = device.frameTimings();
        if (timings.gpuTimesAvailable && timings.frameNumber > 0)
        {
            REQUIRE(timings.timers.size() == 3);
            CHECK(timings.timers[0].name == "Clear");
            CHECK(timings.timers[1].name == "Scratch");
            CHECK(timings.timers[2].name == "Load");
            for (const kay::rhi::GpuTimerResult& timer : timings.timers)
            {
                CHECK(timer.depth == 0u);
                CHECK(timer.milliseconds >= 0.0);
            }
            timed = true;
        }
    }
    CHECK(drawn > 0u);
    CHECK(timed == device.gpuTimersSupported());
    // Each frame took the same temporary texture back.
    CHECK(pool.textureCount() == 1u);
    device.waitIdle();
    checkNoMessages(device);
}
