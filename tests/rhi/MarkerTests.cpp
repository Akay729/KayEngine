// SPDX-License-Identifier: MIT
// GPU markers (CommandList::beginMarker, Device::gpuProgress), with the window of PresentFixture.h. No test
// loses the device on purpose, since that can freeze the desktop: these check that the markers advance in
// frames that go well. Where the driver has none (llvmpipe), or gives them only after a loss (NVIDIA), they
// check that recording them is harmless.

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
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

using kay::u32;
using kay::u64;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::FrameProgress;
using kay::rhi::GpuMarkerState;
using kay::rhi::GpuMarkerStatus;
using kay::tests::PresentFixture;

// Renders a frame with a marker for each name, around a clear.
void renderMarkedFrame(PresentFixture& fixture, const std::vector<std::string>& names)
{
    REQUIRE(fixture.beginFrame());
    CommandList commands = fixture.device->commandList();
    for (const std::string& name : names)
    {
        commands.beginMarker(name);
        fixture.device->clearBackbuffer(0.2f, 0.2f, 0.2f);
        commands.endMarker();
    }
    fixture.device->endFrame();
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

} // namespace

TEST_CASE("rhi::Device: the GPU markers follow the frames")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    CHECK(device.gpuProgress().empty()); // no frame yet

    // More frames than slots, each with its own markers: a slot used again must not show the old ones.
    constexpr u32 kFrames = 7;
    for (u32 frame = 1; frame <= kFrames; ++frame)
    {
        CAPTURE(frame);
        std::vector<std::string> names{"First of " + std::to_string(frame), "Second"};
        if (frame % 2 == 0)
        {
            names.push_back("Third, in even frames");
        }
        renderMarkedFrame(fixture, names);
        device.waitIdle();

        const std::vector<FrameProgress> frames = device.gpuProgress();
        if (frames.empty())
        {
            MESSAGE("no GPU markers to read on " << device.gpuInfo().name);
            // Mesa's driver for AMD has them: there a silent skip would hide a mistake.
            REQUIRE(device.gpuInfo().driver.find("radv") == std::string::npos);
            break;
        }
        REQUIRE(device.gpuMarkersSupported());
        REQUIRE(frames.size() == (frame == 1 ? 1u : kay::rhi::kFramesInFlight));
        // The last frame, all finished: its last marker too.
        const FrameProgress& last = frames.back();
        CHECK(last.frameNumber == frame);
        REQUIRE(last.markers.size() == names.size());
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            CHECK(last.markers[i].name == names[i]);
            CHECK((last.markers[i].state == GpuMarkerState::Finished));
        }
        if (frames.size() > 1)
        {
            CHECK(frames.front().frameNumber == u64{frame} - 1);
        }
    }

    // While a frame is recorded its slot, with the markers of an older frame, is left out.
    REQUIRE(fixture.beginFrame());
    for (const FrameProgress& progress : device.gpuProgress())
    {
        CHECK(progress.frameNumber == kFrames);
    }
    device.endFrame();
    checkNoMessages(device);
}

TEST_CASE("rhi::Device: the GPU markers can be read while the GPU works")
{
    // What a lost device leaves behind is what the GPU had written until then, with its work unfinished.
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    Device& device = *fixture.device;
    renderMarkedFrame(fixture, {"First"});
    if (device.gpuProgress().empty())
    {
        MESSAGE("no GPU markers to read on " << device.gpuInfo().name);
        REQUIRE(device.gpuInfo().driver.find("radv") == std::string::npos);
        return;
    }

    kay::rhi::TextureDesc textureDesc;
    textureDesc.debugName = "Busy target";
    textureDesc.width = 64;
    textureDesc.height = 64;
    textureDesc.format = kay::rhi::Format::Rgba16Float;
    textureDesc.usage = kay::rhi::TextureUsage::Storage;
    const kay::rhi::TextureHandle texture = device.createTexture(textureDesc);
    REQUIRE(texture.isValid());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "timer_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.debugName = "Busy";
    pipelineDesc.shader = *shader;
    pipelineDesc.entryPoint = "csBusy";
    const kay::rhi::PipelineHandle pipeline = device.createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());

    // Mirror of the push constants of tests/shaders/timer_test.slang. Tens of milliseconds on an integrated
    // GPU: far from the seconds after which a driver gives a GPU up for lost.
    struct BusyConstants
    {
        u32 storageTexture = 0;
        u32 iterations = 300'000;
    };
    REQUIRE(fixture.beginFrame());
    CommandList commands = device.commandList();
    commands.beginMarker("Before");
    commands.transition(texture, kay::rhi::TextureState::Storage);
    commands.endMarker();
    commands.beginMarker("Busy");
    commands.bindPipeline(pipeline);
    commands.pushConstants(BusyConstants{device.textureIndex(texture)});
    commands.dispatch(8, 8);
    commands.transition(texture, kay::rhi::TextureState::Storage); // what follows waits for the dispatch
    commands.endMarker();
    commands.beginMarker("After");
    device.clearBackbuffer(0.0f, 0.0f, 0.0f);
    commands.endMarker();
    device.endFrame();

    u32 seenRunning = 0;
    bool finished = false;
    for (u32 attempt = 0; attempt < 20'000 && !finished; ++attempt)
    {
        const std::vector<FrameProgress> frames = device.gpuProgress();
        REQUIRE_FALSE(frames.empty());
        const std::vector<GpuMarkerStatus>& markers = frames.back().markers;
        REQUIRE(markers.size() == 3u);
        if (markers[0].state == GpuMarkerState::Finished && markers[1].state == GpuMarkerState::Running &&
            markers[2].state != GpuMarkerState::Finished)
        {
            ++seenRunning;
        }
        finished = markers[2].state == GpuMarkerState::Finished;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    CHECK(finished);
    MESSAGE("the busy part was seen running " << seenRunning << " times");
    CHECK(seenRunning > 0u);
    device.waitIdle();
    checkNoMessages(device);
}

TEST_CASE("rhi::Device: the GPU markers can be off")
{
    kay::platform::PlatformDesc platformDesc;
    platformDesc.appName = "kay-tests";
    platformDesc.videoDriver = "offscreen";
    PresentFixture fixture;
    fixture.platform = kay::platform::Platform::create(platformDesc);
    REQUIRE(fixture.platform.has_value());
    kay::platform::WindowDesc windowDesc;
    windowDesc.width = kay::tests::kWindowWidth;
    windowDesc.height = kay::tests::kWindowHeight;
    fixture.window = kay::platform::Window::create(*fixture.platform, windowDesc);
    REQUIRE(fixture.window.has_value());
    kay::rhi::DeviceDesc deviceDesc;
    deviceDesc.window = &*fixture.window;
    deviceDesc.gpuMarkers = false;
    fixture.device = Device::create(deviceDesc);
    REQUIRE(fixture.device.has_value());

    CHECK_FALSE(fixture.device->gpuMarkersSupported());
    renderMarkedFrame(fixture, {"Unseen"});
    fixture.device->waitIdle();
    CHECK(fixture.device->gpuProgress().empty());
    checkNoMessages(*fixture.device);
}

TEST_CASE("rhi::CommandList: GPU markers record nothing in submitImmediate")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(/*vsync=*/false));
    CHECK(fixture.device->submitImmediate(
        [](CommandList& commands)
        {
            commands.beginMarker("Outside the frames");
            commands.endMarker();
        }));
    CHECK(fixture.device->gpuProgress().empty());
    checkNoMessages(*fixture.device);
}

TEST_CASE("rhi: the progress of a frame as text")
{
    FrameProgress progress;
    progress.frameNumber = 12;
    CHECK(toString(progress) == "frame 12: no markers");
    progress.markers = {GpuMarkerStatus{"Shadow", GpuMarkerState::Finished},
                        GpuMarkerStatus{"GBuffer", GpuMarkerState::Finished},
                        GpuMarkerStatus{"Lighting", GpuMarkerState::Running},
                        GpuMarkerStatus{"TAA", GpuMarkerState::Waiting},
                        GpuMarkerStatus{"ImGui", GpuMarkerState::Waiting}};
    CHECK(toString(progress) == "frame 12: finished Shadow, GBuffer; running Lighting; not begun TAA, ImGui");
    progress.markers = {GpuMarkerStatus{"Shadow", GpuMarkerState::Waiting}};
    CHECK(toString(progress) == "frame 12: not begun Shadow");
}
