// SPDX-License-Identifier: MIT
// Frame timing: the CPU and GPU times of frames (Device::frameTimings) and GPU timers
// (CommandList::beginTimer), with the window of PresentFixture.h. The busy shader is
// tests/shaders/timer_test.slang.
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f64;
using kay::u32;
using kay::u64;
using kay::rhi::CommandList;
using kay::rhi::ComputePipelineDesc;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::FrameTimings;
using kay::rhi::GpuTimerResult;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureDesc;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::PresentFixture;

// Mirror of the push constants of tests/shaders/timer_test.slang: 8 bytes, scalar layout.
struct BusyConstants
{
    u32 storageTexture = 0;
    u32 iterations = 0;
};
static_assert(sizeof(BusyConstants) == 8);

// The busy shader runs one thread per texel: 8 x 8 workgroups of 8 x 8 threads.
constexpr u32 kBusyTextureSize = 64;
constexpr u32 kLightIterations = 1;
// About 0.2 ms on an RTX 4060 and 16 ms on llvmpipe, where the light run takes 0.004 and 0.2 ms.
constexpr u32 kHeavyIterations = 20'000;

// Timestamps are whole ticks, and timers that should touch may differ by a tick or so: this much slack, in
// milliseconds, when comparing timers that contain one another.
constexpr f64 kTimerSlack = 0.001;

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

} // namespace

TEST_CASE("rhi::Device measures the CPU and GPU time of every frame")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    CHECK(device.frameTimings().frameNumber == 0u);

    // A pause between two frames stands for the application's work, such as updating the scene: it counts in
    // the CPU time of the next frame.
    constexpr std::chrono::milliseconds kPause{20};
    constexpr u32 kFrames = 10;
    u64 lastTimedFrame = 0;
    for (u32 frame = 1; frame <= kFrames; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.beginFrame());
        const FrameTimings& timings = device.frameTimings();
        if (timings.frameNumber != lastTimedFrame)
        {
            // Every frame's times arrive, in order, once the GPU has finished it.
            CHECK(timings.frameNumber == lastTimedFrame + 1);
            CHECK(timings.frameNumber < frame);
            lastTimedFrame = timings.frameNumber;

            // The first frame starts at its beginFrame; the others after the pause that precedes it.
            CHECK(timings.cpuMilliseconds >= 0.0);
            if (timings.frameNumber > 1)
            {
                CHECK(timings.cpuMilliseconds >= static_cast<f64>(kPause.count()));
            }
            // The interval between two frames holds the CPU time and the waits; the first has none before it.
            CHECK(timings.intervalAvailable == (timings.frameNumber > 1));
            CHECK(timings.intervalMilliseconds >=
                  (timings.intervalAvailable ? timings.cpuMilliseconds : 0.0));
            CHECK(timings.gpuTimesAvailable == device.gpuTimersSupported());
            CHECK(timings.gpuMilliseconds >= 0.0);
            // The even frames have a timer around the clear, the odd ones none.
            const bool timed = timings.gpuTimesAvailable && timings.frameNumber % 2 == 0;
            REQUIRE(timings.timers.size() == (timed ? 1u : 0u));
            if (timed)
            {
                const GpuTimerResult& clear = timings.timers[0];
                CHECK(clear.name == "Clear");
                CHECK(clear.depth == 0u);
                CHECK(clear.milliseconds >= 0.0);
                CHECK(timings.gpuMilliseconds + kTimerSlack >= clear.milliseconds);
            }
        }

        CommandList commands = device.commandList();
        if (frame % 2 == 0)
        {
            commands.beginTimer("Clear");
        }
        device.clearBackbuffer(0.2f, 0.2f, 0.2f);
        if (frame % 2 == 0)
        {
            commands.endTimer();
        }
        device.endFrame();
        std::this_thread::sleep_for(kPause);
    }
    // The last frames are still in flight: their times come with the next beginFrame calls.
    CHECK(lastTimedFrame >= kFrames - 2);
    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("rhi::Device measures no interval across a skipped frame")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;

    constexpr std::chrono::milliseconds kPause{20};
    constexpr u32 kFrames = 8;
    constexpr u32 kSkippedBefore = 4;
    u64 lastTimedFrame = 0;
    for (u32 frame = 1; frame <= kFrames; ++frame)
    {
        CAPTURE(frame);
        if (frame == kSkippedBefore)
        {
            // What the loop of a program does while its window is minimized.
            CHECK_FALSE(device.beginFrame({0, 0}));
            std::this_thread::sleep_for(kPause);
        }
        // Not PresentFixture::beginFrame, which would hide a second skipped frame.
        fixture.platform->pumpEvents(*fixture.window, fixture.input);
        REQUIRE(device.beginFrame(fixture.window->pixelSize()));
        const FrameTimings& timings = device.frameTimings();
        if (timings.frameNumber != lastTimedFrame)
        {
            lastTimedFrame = timings.frameNumber;
            CAPTURE(lastTimedFrame);
            const bool follows = lastTimedFrame != 1 && lastTimedFrame != kSkippedBefore;
            CHECK(timings.intervalAvailable == follows);
            CHECK((timings.intervalMilliseconds > 0.0) == follows);
        }
        device.clearBackbuffer(0.2f, 0.2f, 0.2f);
        device.endFrame();
    }
    // The frames around the skipped one have been read.
    CHECK(lastTimedFrame > kSkippedBefore);
    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("rhi::CommandList: a GPU timer around more work measures more")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    if (!device.gpuTimersSupported())
    {
        MESSAGE("skipped: the GPU writes no timestamps");
        return;
    }

    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "timer_test.spv");
    REQUIRE(shader.has_value());
    ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.entryPoint = "csBusy";
    pipelineDesc.debugName = "test: busy";
    const PipelineHandle pipeline = device.createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());
    TextureDesc textureDesc;
    textureDesc.width = kBusyTextureSize;
    textureDesc.height = kBusyTextureSize;
    textureDesc.format = Format::Rgba16Float;
    textureDesc.usage = TextureUsage::Storage;
    textureDesc.debugName = "test: busy target";
    const TextureHandle target = device.createTexture(textureDesc);
    REQUIRE(target.isValid());

    // Runs the busy shader once. Every run writes the same texture: the transition orders it after the
    // previous one.
    const auto runBusy = [&device, target](CommandList& commands, u32 iterations)
    {
        commands.transition(target, TextureState::Storage);
        commands.pushConstants(BusyConstants{device.textureIndex(target), iterations});
        commands.dispatch(kBusyTextureSize / 8, kBusyTextureSize / 8);
    };

    // The same frame several times: the times of the first ones arrive while the last ones are recorded.
    for (u32 frame = 0; frame < 6; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.beginFrame());
        CommandList commands = device.commandList();
        commands.bindPipeline(pipeline);
        commands.beginTimer("Outer");
        commands.beginTimer("Light");
        runBusy(commands, kLightIterations);
        commands.endTimer();
        commands.beginTimer("Heavy");
        runBusy(commands, kHeavyIterations);
        commands.endTimer();
        commands.endTimer();
        device.clearBackbuffer(0.0f, 0.0f, 0.0f);
        device.endFrame();
    }

    const FrameTimings& timings = device.frameTimings();
    REQUIRE(timings.frameNumber > 0u);
    REQUIRE(timings.gpuTimesAvailable);
    REQUIRE(timings.timers.size() == 3u);
    const GpuTimerResult& outer = timings.timers[0];
    const GpuTimerResult& light = timings.timers[1];
    const GpuTimerResult& heavy = timings.timers[2];
    CHECK(outer.name == "Outer");
    CHECK(outer.depth == 0u);
    CHECK(light.name == "Light");
    CHECK(light.depth == 1u);
    CHECK(heavy.name == "Heavy");
    CHECK(heavy.depth == 1u);
    INFO("frame ", timings.gpuMilliseconds, " ms, outer ", outer.milliseconds, " ms, light ",
         light.milliseconds, " ms, heavy ", heavy.milliseconds, " ms");

    CHECK(light.milliseconds >= 0.0);
    CHECK(heavy.milliseconds > 2.0 * light.milliseconds);
    // Each timestamp waits for all the work recorded before it: the nested timers fit in the outer one, and
    // the frame holds them all.
    CHECK(outer.milliseconds + kTimerSlack >= light.milliseconds + heavy.milliseconds);
    CHECK(timings.gpuMilliseconds + kTimerSlack >= outer.milliseconds);
    device.waitIdle();
    checkNoMessages(device);
}
