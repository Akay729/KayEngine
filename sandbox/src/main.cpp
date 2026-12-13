// SPDX-License-Identifier: MIT
// KayEngine sandbox: opens a window and draws a textured cube, with a depth buffer, over a background that
// slowly changes color. The frame goes through the render graph: one pass, "Cube". A free camera explores the
// scene with mouse and keyboard. The title shows the frame rate, the frame rate the machine could reach and
// the CPU and GPU time of a frame.

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <format>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Camera.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::math::Vec3;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::MouseButton;
using kay::platform::Platform;
using kay::platform::PlatformDesc;
using kay::platform::Window;
using kay::platform::WindowDesc;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;
using kay::scene::Camera;
using kay::scene::FlyCameraInput;

constexpr const char* kUsage =
    "Usage: kay-sandbox [--frames N] [--no-vsync] [--help]\n"
    "\n"
    "  --frames N  exit after N frames and print statistics of the frame, CPU and GPU times; exit code 1 if\n"
    "              Vulkan reported validation or loader messages, or the video memory went over the budget\n"
    "              simulated with KAY_VRAM_BUDGET_MB\n"
    "  --no-vsync  present as fast as possible instead of in step with the display\n"
    "  --help      show this help and exit\n"
    "\n"
    "Controls: hold the right mouse button to look around; W A S D to move, Q and E to go down and up, "
    "Shift\n"
    "to go faster; Space brightens the background; Esc quits.\n";

// Pause after an iteration that drew nothing (minimized window, no swapchain image), so the loop does not
// spin. Drawn frames need no pause: presenting with vsync paces the loop.
constexpr std::chrono::milliseconds kIdleSleep{16};
// Frame times kept for the statistics of --frames, at most.
constexpr usize kMaxFrameTimes = 1'000'000;

// Camera controls.
constexpr f32 kLookRadiansPerPixel = 0.0025f; // about 0.14 degrees per pixel of mouse motion
constexpr f32 kMoveSpeed = 3.0f;              // meters per second
constexpr f32 kFastMoveSpeed = 12.0f;         // with Shift
// Longest time step the camera moves by: after a stall (a window drag, a breakpoint) it does not jump away.
constexpr f32 kMaxCameraStep = 0.1f;

struct Options
{
    u64 frameLimit = std::numeric_limits<u64>::max(); // default: run until the window closes
    bool vsync = true;
    bool showHelp = false;
};

// Parses a non-negative decimal integer; the whole text must be the number.
[[nodiscard]] std::optional<u64> parseCount(std::string_view text)
{
    u64 value = 0;
    const char* const last = text.data() + text.size();
    const auto [parsedEnd, errorCode] = std::from_chars(text.data(), last, value);
    if (errorCode != std::errc{} || parsedEnd != last)
    {
        return std::nullopt;
    }
    return value;
}

// Returns nullopt on a usage error, after printing the reason to stderr.
[[nodiscard]] std::optional<Options> parseOptions(int argc, char** argv)
{
    Options options;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--help")
        {
            options.showHelp = true;
            return options;
        }
        if (argument == "--no-vsync")
        {
            options.vsync = false;
            continue;
        }
        if (argument == "--frames")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --frames needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> frames = parseCount(argv[i]);
            if (!frames)
            {
                std::fprintf(stderr, "kay-sandbox: invalid frame count '%s'\n", argv[i]);
                return std::nullopt;
            }
            options.frameLimit = *frames;
            continue;
        }
        std::fprintf(stderr, "kay-sandbox: unknown option '%s'\n", argv[i]);
        return std::nullopt;
    }
    return options;
}

// The keys and the mouse, translated into what the camera understands. The mouse turns the camera only while
// the right button is held (`looking`).
[[nodiscard]] FlyCameraInput flyInputFrom(const Input& input, bool looking)
{
    const auto axis = [&input](Key negative, Key positive)
    {
        return (input.isKeyDown(positive) ? 1.0f : 0.0f) - (input.isKeyDown(negative) ? 1.0f : 0.0f);
    };
    FlyCameraInput fly;
    fly.move = Vec3(axis(Key::A, Key::D), axis(Key::Q, Key::E), axis(Key::S, Key::W));
    if (looking)
    {
        // Moving the mouse right turns right, moving it down looks down.
        fly.yawDelta = -input.mouseDeltaX() * kLookRadiansPerPixel;
        fly.pitchDelta = -input.mouseDeltaY() * kLookRadiansPerPixel;
    }
    fly.speed =
        input.isKeyDown(Key::LeftShift) || input.isKeyDown(Key::RightShift) ? kFastMoveSpeed : kMoveSpeed;
    return fly;
}

// Mirror of the push constants of shaders/mesh.slang: 80 bytes, scalar layout.
struct MeshPushConstants
{
    kay::math::Mat4 clipFromObject{};
    u64 vertices = 0;      // Device::bufferAddress
    u32 albedoTexture = 0; // Device::textureIndex
    u32 padding = 0;
};
static_assert(sizeof(MeshPushConstants) == 80, "must match PushConstants in shaders/mesh.slang");

// The GPU resources of the cube. The device destroys them when it goes.
struct Cube
{
    BufferHandle vertices;
    BufferHandle indices;
    u32 indexCount = 0;
    TextureHandle albedo;
    PipelineHandle pipeline;
};

// Uploads the cube and its texture and creates its pipeline. Logs why and returns nullopt on failure.
[[nodiscard]] std::optional<Cube> createCube(Device& device, const kay::assets::Image& image,
                                             std::span<const std::byte> shader)
{
    const kay::assets::Mesh mesh = kay::assets::makeCube(1.0f);
    Cube cube;
    cube.indexCount = static_cast<u32>(mesh.indices.size());

    kay::rhi::BufferDesc vertexDesc;
    vertexDesc.size = mesh.vertices.size() * sizeof(kay::assets::MeshVertex);
    vertexDesc.debugName = "Cube vertices";
    cube.vertices = device.createBuffer(vertexDesc);
    kay::rhi::BufferDesc indexDesc;
    indexDesc.size = mesh.indices.size() * sizeof(kay::u16);
    indexDesc.indexData = true;
    indexDesc.debugName = "Cube indices";
    cube.indices = device.createBuffer(indexDesc);
    if (!cube.vertices || !cube.indices ||
        !device.uploadBuffer(cube.vertices, 0, std::as_bytes(std::span(mesh.vertices))) ||
        !device.uploadBuffer(cube.indices, 0, std::as_bytes(std::span(mesh.indices))))
    {
        return std::nullopt;
    }

    kay::rhi::TextureDesc textureDesc;
    textureDesc.width = image.width;
    textureDesc.height = image.height;
    textureDesc.mipLevels = static_cast<u32>(image.levels.size());
    textureDesc.format = Format::Rgba8Srgb;
    textureDesc.usage = kay::rhi::TextureUsage::Sampled;
    textureDesc.debugName = "Cube albedo";
    cube.albedo = device.createTexture(textureDesc);
    if (!cube.albedo)
    {
        return std::nullopt;
    }
    for (u32 level = 0; level < textureDesc.mipLevels; ++level)
    {
        if (!device.uploadTexture(cube.albedo, level, image.levelPixels(level)))
        {
            return std::nullopt;
        }
    }

    kay::rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = shader;
    pipelineDesc.colorFormats = {device.backbufferFormat()};
    pipelineDesc.depthFormat = Format::D32Float;
    pipelineDesc.depthTest = true;
    pipelineDesc.depthWrite = true;
    pipelineDesc.debugName = "Mesh";
    cube.pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!cube.pipeline)
    {
        return std::nullopt;
    }
    return cube;
}

// The frame rate the CPU and the GPU could sustain without waiting for the display: the slower of the two
// sets the pace. 0 when there is no time to go by.
[[nodiscard]] f64 possibleFps(f64 cpuMilliseconds, f64 gpuMilliseconds)
{
    const f64 slowest = std::max(cpuMilliseconds, gpuMilliseconds);
    return slowest > 0.0 ? 1000.0 / slowest : 0.0;
}

// Logs the mean, median, 95th and 99th percentiles and maximum of a series of times in milliseconds, and
// returns the mean; nothing is logged, and 0 returned, for an empty series.
f64 logTimeStatistics(std::string_view what, std::vector<f64> milliseconds, std::string_view note = {})
{
    if (milliseconds.empty())
    {
        return 0.0;
    }
    std::sort(milliseconds.begin(), milliseconds.end());
    const usize count = milliseconds.size();
    // Nearest rank: the smallest time that at least `percent` of the frames do not exceed.
    const auto percentile = [&milliseconds, count](f64 percent)
    {
        const auto rank = static_cast<usize>(std::ceil(percent / 100.0 * static_cast<f64>(count)));
        return milliseconds[std::clamp<usize>(rank, 1, count) - 1];
    };
    const f64 mean = std::accumulate(milliseconds.begin(), milliseconds.end(), 0.0) / static_cast<f64>(count);
    kay::logInfo("{} over {} frames: mean {:.2f} ms, median {:.2f}, p95 {:.2f}, p99 {:.2f}, max {:.2f} ms{}",
                 what, count, mean, percentile(50.0), percentile(95.0), percentile(99.0), milliseconds.back(),
                 note);
    return mean;
}

// The times collected with --frames, kept for the statistics at exit.
struct FrameStatistics
{
    std::vector<f64> frameTimes; // milliseconds between consecutive drawn frames
    std::vector<f64> cpuTimes;   // FrameTimings::cpuMilliseconds
    std::vector<f64> gpuTimes;   // FrameTimings::gpuMilliseconds, when the GPU can time its work
};

// Statistics of the frame, CPU and GPU times, then the frame rate on screen and the one the machine could
// reach.
void logFrameStatistics(FrameStatistics statistics, bool vsync, bool gpuTimersSupported)
{
    const f64 frameMean = logTimeStatistics("Frame time", std::move(statistics.frameTimes),
                                            vsync ? " (vsync on)" : " (vsync off)");
    const f64 cpuMean = logTimeStatistics("CPU time", std::move(statistics.cpuTimes));
    const f64 gpuMean = logTimeStatistics("GPU time", std::move(statistics.gpuTimes));
    if (!gpuTimersSupported)
    {
        kay::logInfo("GPU time: not available on this GPU");
    }
    if (frameMean > 0.0 && cpuMean > 0.0)
    {
        kay::logInfo("Frame rate: {:.0f} fps on screen, {:.0f} possible (limited by the {})",
                     1000.0 / frameMean, possibleFps(cpuMean, gpuMean), cpuMean >= gpuMean ? "CPU" : "GPU");
    }
}

// The CPU and GPU times that arrived since the window title last changed.
struct TimeSums
{
    f64 cpuMilliseconds = 0.0;
    f64 gpuMilliseconds = 0.0;
    u32 frames = 0;
    u32 gpuFrames = 0; // frames with a GPU time

    void add(const kay::rhi::FrameTimings& timings)
    {
        cpuMilliseconds += timings.cpuMilliseconds;
        ++frames;
        if (timings.gpuTimesAvailable)
        {
            gpuMilliseconds += timings.gpuMilliseconds;
            ++gpuFrames;
        }
    }
};

// "KayEngine Sandbox | 144 fps (4700 possible) | CPU 0.21 ms | GPU 0.05 ms | camera 1.6 1.3 2.4"
[[nodiscard]] std::string windowTitle(f64 fps, const TimeSums& times, const Vec3& cameraPosition)
{
    std::string title = std::format("KayEngine Sandbox | {:.0f} fps", fps);
    if (times.frames > 0)
    {
        const f64 cpu = times.cpuMilliseconds / static_cast<f64>(times.frames);
        const f64 gpu = times.gpuFrames > 0 ? times.gpuMilliseconds / static_cast<f64>(times.gpuFrames) : 0.0;
        title += std::format(" ({:.0f} possible) | CPU {:.2f} ms", possibleFps(cpu, gpu), cpu);
        title += times.gpuFrames > 0 ? std::format(" | GPU {:.2f} ms", gpu) : std::string(" | GPU n/a");
    }
    title +=
        std::format(" | camera {:.1f} {:.1f} {:.1f}", cameraPosition.x, cameraPosition.y, cameraPosition.z);
    return title;
}

[[nodiscard]] int runSandbox(const Options& options)
{
    kay::logInfo("KayEngine {} sandbox", KAY_VERSION_STRING);

    PlatformDesc platformDesc;
    platformDesc.appName = "KayEngine Sandbox";
    platformDesc.appIdentifier = "kayengine.sandbox";
    std::optional<Platform> platform = Platform::create(platformDesc);
    if (!platform)
    {
        return 1; // Platform::create has already logged why
    }

    // Read before the window opens, so a broken build does not flash an empty window on screen.
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(platform->basePath() / "shaders" / "mesh.spv");
    const std::optional<kay::assets::Image> image =
        kay::assets::loadImage(platform->basePath() / "content" / "textures" / "checker.png");
    if (!shader || !image)
    {
        return 1; // readBinaryFile and loadImage have already logged why
    }

    WindowDesc windowDesc;
    windowDesc.title = "KayEngine Sandbox";
    windowDesc.width = 1280;
    windowDesc.height = 720;
    std::optional<Window> window = Window::create(*platform, windowDesc);
    if (!window)
    {
        return 1; // Window::create has already logged why
    }

    // Declared after the window, so it is destroyed first: the Vulkan surface must go before the window does.
    DeviceDesc deviceDesc;
    deviceDesc.applicationName = "KayEngine Sandbox";
    deviceDesc.window = &*window;
    deviceDesc.vsync = options.vsync;
    if (const std::optional<std::filesystem::path> userData = platform->userDataPath())
    {
        deviceDesc.pipelineCachePath = *userData / "pipeline-cache.bin";
    }
    std::optional<Device> device = Device::create(deviceDesc);
    if (!device)
    {
        return 1; // Device::create has already logged why
    }
    const std::optional<Cube> cube = createCube(*device, *image, *shader);
    if (!cube)
    {
        return 1; // the device has already logged why
    }
    // The frame's passes, rebuilt every frame, and their temporary textures (the depth buffer), kept between
    // frames. The pool is declared after the device, so it goes first.
    RenderGraph graph;
    TexturePool texturePool(*device);

    // The camera starts where it sees the front, right and top faces of the cube.
    Camera camera;
    camera.position = Vec3(1.6f, 1.3f, 2.4f);
    camera.lookAt(Vec3(0.0f, 0.0f, 0.0f));
    bool looking = false; // right mouse button held: relative mouse mode, the mouse turns the camera

    Input input;
    kay::Stopwatch clock;
    kay::Stopwatch titleStopwatch;
    kay::Stopwatch frameStopwatch;
    // frameStopwatch measures the interval since the previous drawn frame, with no skipped frame in between.
    bool frameIntervalValid = false;
    kay::Stopwatch stepStopwatch;
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    u32 framesSinceTitleUpdate = 0;
    TimeSums titleTimes;
    u64 lastTimedFrame = 0; // FrameTimings::frameNumber of the last times taken in
    // With --frames, the times are kept for the statistics at exit.
    const bool collectStatistics = options.frameLimit != std::numeric_limits<u64>::max();
    FrameStatistics statistics;
    if (collectStatistics)
    {
        const auto capacity = static_cast<usize>(std::min<u64>(options.frameLimit, kMaxFrameTimes));
        statistics.frameTimes.reserve(capacity);
        statistics.cpuTimes.reserve(capacity);
        statistics.gpuTimes.reserve(capacity);
    }

    while (!window->shouldClose() && frameCount < options.frameLimit)
    {
        platform->pumpEvents(*window, input);
        if (input.wasKeyPressed(Key::Escape))
        {
            window->requestClose();
        }

        if (window->consumeResized())
        {
            const Extent2D size = window->pixelSize();
            kay::logDebug("Window resized to {}x{} pixels", size.width, size.height);
        }

        // The camera moves by the real time since the previous iteration, drawn or not.
        const f32 step = std::min(static_cast<f32>(stepStopwatch.elapsedSeconds()), kMaxCameraStep);
        stepStopwatch.reset();
        if (input.isMouseButtonDown(MouseButton::Right) != looking)
        {
            looking = !looking;
            window->setRelativeMouseMode(looking); // logs on failure; the mouse then still turns the camera
        }
        kay::scene::applyFlyInput(camera, flyInputFrom(input, looking), step);

        // beginFrame decides whether there is anything to draw into: not while the window is minimized or has
        // zero size. Calling it at every iteration also keeps the pauses out of the CPU times.
        const bool drawing = device->beginFrame(window->pixelSize());
        if (drawing)
        {
            // A slow cycle through dark colors shows that frames keep coming; Space brightens it, a visible
            // check that keyboard input reaches the loop. Linear values: the sRGB swapchain encodes them.
            const auto phase = static_cast<f32>(clock.elapsedSeconds()) * 0.5f;
            const f32 brightness = input.isKeyDown(Key::Space) ? 3.0f : 1.0f;
            const std::array<f32, 4> background = {
                brightness * (0.02f + 0.015f * (1.0f + std::sin(phase))),
                brightness * (0.02f + 0.015f * (1.0f + std::sin(phase + 2.1f))),
                brightness * (0.04f + 0.015f * (1.0f + std::sin(phase + 4.2f))), 1.0f};

            const Extent2D size = device->backbufferSize();
            const f32 aspect = static_cast<f32>(size.width) / static_cast<f32>(size.height);
            MeshPushConstants constants;
            constants.clipFromObject =
                camera.projectionMatrix(aspect) * camera.viewMatrix(); // the cube stays at the origin
            constants.vertices = device->bufferAddress(cube->vertices);
            constants.albedoTexture = device->textureIndex(cube->albedo);

            // The depth buffer is a temporary texture of the graph: the pool keeps it between frames and
            // replaces it when the size changes. The graph also times the pass and labels it for RenderDoc.
            graph.clear();
            const GraphTexture backbuffer = graph.importTexture(
                device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
            const GraphTexture depth =
                graph.createTexture({size.width, size.height, Format::D32Float, {}, "Depth"});
            graph.addPass("Cube")
                .colorAttachment(backbuffer, kay::rhi::LoadOp::Clear, background)
                .depthAttachment(depth, kay::rhi::LoadOp::Clear)
                .execute(
                    [&cube, &constants](CommandList& commands)
                    {
                        commands.bindPipeline(cube->pipeline);
                        commands.pushConstants(constants);
                        commands.bindIndexBuffer(cube->indices);
                        commands.drawIndexed(cube->indexCount);
                    });
            CommandList commands = device->commandList();
            if (!graph.execute(texturePool, commands))
            {
                return 1; // the graph has already logged why
            }
            device->endFrame();

            // A pause, such as a minimized window, is not a frame time: the interval counts only when no
            // frame was skipped since the previous drawn one. The first interval also holds the start-up.
            if (collectStatistics && frameIntervalValid && statistics.frameTimes.size() < kMaxFrameTimes)
            {
                statistics.frameTimes.push_back(frameStopwatch.elapsedMilliseconds());
            }
            frameStopwatch.reset();
            frameIntervalValid = true;
            ++drawnFrames;
        }
        else
        {
            frameIntervalValid = false;
            std::this_thread::sleep_for(kIdleSleep);
        }

        // beginFrame brings the times of a finished frame, usually two frames old.
        const kay::rhi::FrameTimings& timings = device->frameTimings();
        if (timings.frameNumber != lastTimedFrame)
        {
            lastTimedFrame = timings.frameNumber;
            titleTimes.add(timings);
            // The first frame also creates the swapchain: left out, like its frame time.
            if (collectStatistics && timings.frameNumber > 1 && statistics.cpuTimes.size() < kMaxFrameTimes)
            {
                statistics.cpuTimes.push_back(timings.cpuMilliseconds);
                if (timings.gpuTimesAvailable)
                {
                    statistics.gpuTimes.push_back(timings.gpuMilliseconds);
                }
            }
        }

        ++frameCount;
        if (drawing)
        {
            ++framesSinceTitleUpdate;
        }
        const f64 elapsed = titleStopwatch.elapsedSeconds();
        if (elapsed >= 1.0)
        {
            const f64 fps = static_cast<f64>(framesSinceTitleUpdate) / elapsed;
            window->setTitle(windowTitle(fps, titleTimes, camera.position));
            framesSinceTitleUpdate = 0;
            titleTimes = TimeSums{};
            titleStopwatch.reset();
        }
    }

    kay::logInfo("Exiting after {} frames, {} drawn", frameCount, drawnFrames);
    logFrameStatistics(std::move(statistics), options.vsync, device->gpuTimersSupported());
    device->waitIdle();
    const kay::rhi::MemoryStats memory = device->memoryStats();
    constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;
    kay::logInfo(
        "Video memory: {:.1f} MiB used in {:.1f} MiB reserved, budget {:.0f} MiB{}; {} buffers, {} textures",
        static_cast<f64>(memory.videoMemoryUsed) / kBytesPerMiB,
        static_cast<f64>(memory.videoMemoryReserved) / kBytesPerMiB,
        static_cast<f64>(memory.videoMemoryBudget) / kBytesPerMiB,
        memory.budgetSimulated ? " (simulated)" : "", memory.liveBuffers, memory.liveTextures);
    // Validation and loader messages fail the run, so an automated smoke test (--frames N) catches them.
    int exitCode = 0;
    if (const u32 messages = device->validationMessageCount(); messages > 0)
    {
        kay::logError("The Vulkan validation layer reported {} messages: see the log above", messages);
        exitCode = 1;
    }
    if (const u32 messages = device->loaderMessageCount(); messages > 0)
    {
        kay::logError("The Vulkan loader reported {} messages, usually a problem of the installed drivers or "
                      "layers: see the log above and ARCHITECTURE.md §9",
                      messages);
        exitCode = 1;
    }
    if (const u32 overruns = device->memoryBudgetOverruns(); overruns > 0)
    {
        kay::logError("Video memory went over the simulated budget {} times: see the log above", overruns);
        exitCode = 1;
    }
    return exitCode;
}

} // namespace

int main(int argc, char** argv)
{
    const std::optional<Options> options = parseOptions(argc, argv);
    if (!options)
    {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (options->showHelp)
    {
        std::fputs(kUsage, stdout);
        return 0;
    }
    return runSandbox(*options);
}
