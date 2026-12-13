// SPDX-License-Identifier: MIT
// KayEngine sandbox: opens a window and draws a textured cube with Vulkan, with a depth buffer, over a
// background that slowly changes color. The camera is fixed until M2.4.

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
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::Platform;
using kay::platform::PlatformDesc;
using kay::platform::Window;
using kay::platform::WindowDesc;
using kay::rhi::BufferHandle;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::Format;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;

constexpr const char* kUsage =
    "Usage: kay-sandbox [--frames N] [--no-vsync] [--help]\n"
    "\n"
    "  --frames N  exit after N frames and print frame time statistics; exit code 1 if Vulkan reported\n"
    "              validation or loader messages, or the video memory went over the budget simulated with\n"
    "              KAY_VRAM_BUDGET_MB\n"
    "  --no-vsync  present as fast as possible instead of in step with the display\n"
    "  --help      show this help and exit\n";

// Pause after an iteration that drew nothing (minimized window, no swapchain image), so the loop does not
// spin. Drawn frames need no pause: presenting with vsync paces the loop.
constexpr std::chrono::milliseconds kIdleSleep{16};
// Frame times kept for the statistics of --frames, at most.
constexpr usize kMaxFrameTimes = 1'000'000;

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

// Column-major 4x4 matrices and 3D vectors, written by hand until the math module arrives (M2.4).
using Vec3 = std::array<f32, 3>;
using Mat4 = std::array<f32, 16>;

[[nodiscard]] Vec3 subtract(const Vec3& a, const Vec3& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

[[nodiscard]] f32 dot(const Vec3& a, const Vec3& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

[[nodiscard]] Vec3 cross(const Vec3& a, const Vec3& b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

[[nodiscard]] Vec3 normalize(const Vec3& v)
{
    const f32 length = std::sqrt(dot(v, v));
    return {v[0] / length, v[1] / length, v[2] / length};
}

// a * b
[[nodiscard]] Mat4 multiply(const Mat4& a, const Mat4& b)
{
    Mat4 result{};
    for (usize column = 0; column < 4; ++column)
    {
        for (usize row = 0; row < 4; ++row)
        {
            f32 sum = 0.0f;
            for (usize k = 0; k < 4; ++k)
            {
                sum += a[k * 4 + row] * b[column * 4 + k];
            }
            result[column * 4 + row] = sum;
        }
    }
    return result;
}

// Right-handed perspective projection with reversed Z and the far plane at infinity (ARCHITECTURE.md §4):
// depth 1 on the near plane, towards 0 far away. No Y flip: the viewport's negative height takes care of it.
[[nodiscard]] Mat4 perspectiveReverseZ(f32 fovY, f32 aspect, f32 near)
{
    const f32 focal = 1.0f / std::tan(fovY * 0.5f);
    return {focal / aspect, 0.0f,  0.0f, 0.0f,  //
            0.0f,           focal, 0.0f, 0.0f,  //
            0.0f,           0.0f,  0.0f, -1.0f, //
            0.0f,           0.0f,  near, 0.0f};
}

// View matrix of a camera at `eye` looking at `target`; the camera looks along its -Z, with Y up.
[[nodiscard]] Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
{
    const Vec3 forward = normalize(subtract(target, eye));
    const Vec3 right = normalize(cross(forward, up));
    const Vec3 cameraUp = cross(right, forward);
    return {right[0],         cameraUp[0],         -forward[0],       0.0f, //
            right[1],         cameraUp[1],         -forward[1],       0.0f, //
            right[2],         cameraUp[2],         -forward[2],       0.0f, //
            -dot(right, eye), -dot(cameraUp, eye), dot(forward, eye), 1.0f};
}

// Mirror of the push constants of shaders/mesh.slang: 80 bytes, scalar layout.
struct MeshPushConstants
{
    Mat4 clipFromObject{};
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

// The depth buffer follows the size of the backbuffer: recreated when it changes.
[[nodiscard]] bool updateDepthBuffer(Device& device, TextureHandle& depth, Extent2D& depthSize)
{
    const Extent2D size = device.backbufferSize();
    if (depth && size == depthSize)
    {
        return true;
    }
    device.destroyTexture(depth); // goes when the frames in flight that use it have finished
    kay::rhi::TextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    desc.format = Format::D32Float;
    desc.usage = kay::rhi::TextureUsage::DepthAttachment;
    desc.debugName = "Depth";
    depth = device.createTexture(desc);
    depthSize = size;
    return depth.isValid();
}

// Mean, median, 95th and 99th percentiles and maximum of the frame times, in the log.
void logFrameStatistics(std::vector<f64> milliseconds, bool vsync)
{
    if (milliseconds.empty())
    {
        return;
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
    kay::logInfo(
        "Frame time over {} frames: mean {:.2f} ms ({:.0f} fps), median {:.2f}, p95 {:.2f}, p99 {:.2f}, "
        "max {:.2f} ms ({})",
        count, mean, 1000.0 / mean, percentile(50.0), percentile(95.0), percentile(99.0), milliseconds.back(),
        vsync ? "vsync on" : "vsync off");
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

    // A fixed camera that sees the front, right and top faces; M2.4 lets it move.
    const Mat4 view = lookAt({1.6f, 1.3f, 2.4f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    constexpr f32 kFieldOfView = 1.0471976f; // 60 degrees, vertical
    constexpr f32 kNearPlane = 0.1f;

    Input input;
    kay::Stopwatch clock;
    kay::Stopwatch titleStopwatch;
    kay::Stopwatch frameStopwatch;
    TextureHandle depth;
    Extent2D depthSize;
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    u32 framesSinceTitleUpdate = 0;
    // Milliseconds between consecutive drawn frames, kept with --frames for the statistics at exit.
    const bool collectFrameTimes = options.frameLimit != std::numeric_limits<u64>::max();
    std::vector<f64> frameTimes;
    if (collectFrameTimes)
    {
        frameTimes.reserve(static_cast<usize>(std::min<u64>(options.frameLimit, kMaxFrameTimes)));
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

        // A minimized window may still report its old size (Wayland has no minimized state), so beginFrame
        // also decides on its own whether there is anything to draw into.
        const bool drawing = !window->isMinimized() && device->beginFrame(window->pixelSize());
        if (drawing)
        {
            if (!updateDepthBuffer(*device, depth, depthSize))
            {
                return 1;
            }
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
            constants.clipFromObject = multiply(perspectiveReverseZ(kFieldOfView, aspect, kNearPlane), view);
            constants.vertices = device->bufferAddress(cube->vertices);
            constants.albedoTexture = device->textureIndex(cube->albedo);

            CommandList commands = device->commandList();
            // Every frame: the depth buffer is shared by the frames in flight, and the barrier also orders
            // this frame's depth writes after the previous frame's.
            commands.transition(depth, kay::rhi::TextureState::DepthAttachment);
            kay::rhi::RenderingDesc rendering;
            rendering.colorTargets[0] = {device->backbuffer(), kay::rhi::LoadOp::Clear, background};
            rendering.depthTarget = {depth, kay::rhi::LoadOp::Clear, 0.0f};
            commands.beginRendering(rendering);
            commands.bindPipeline(cube->pipeline);
            commands.pushConstants(constants);
            commands.bindIndexBuffer(cube->indices);
            commands.drawIndexed(cube->indexCount);
            commands.endRendering();
            device->endFrame();

            if (collectFrameTimes && drawnFrames > 0 && frameTimes.size() < kMaxFrameTimes)
            {
                frameTimes.push_back(frameStopwatch.elapsedMilliseconds());
            }
            frameStopwatch.reset();
            ++drawnFrames;
        }
        else
        {
            std::this_thread::sleep_for(kIdleSleep);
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
            window->setTitle(std::format("KayEngine Sandbox | {:.0f} fps", fps));
            framesSinceTitleUpdate = 0;
            titleStopwatch.reset();
        }
    }

    kay::logInfo("Exiting after {} frames, {} drawn", frameCount, drawnFrames);
    logFrameStatistics(std::move(frameTimes), options.vsync);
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
