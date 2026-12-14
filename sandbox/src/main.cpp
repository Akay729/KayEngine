// SPDX-License-Identifier: MIT
// KayEngine sandbox: opens a window and draws a textured cube, with a depth buffer, over a background that
// slowly changes color. The frame goes through the render graph: the pass "Cube" draws the 3D image into the
// temporary texture "Scene", at the resolution of the settings; the pass "Output" copies it onto the
// backbuffer; the pass "ImGui" draws the debug panel over it. A free camera explores the scene with mouse and
// keyboard, when ImGui does not want them. The panel shows the frame rate and the CPU and GPU times of the
// frame and of each pass, and changes the settings (vsync, anisotropy, resolution, the pass "Cube"); the
// title shows the frame rate and the times of the frame. F5 rebuilds the shaders and reloads the pipelines
// without restarting. The cube is a mesh instance of a scene::Scene, which also holds the camera: every frame
// what render draws is copied out of the scene into a render::RenderView (SceneView.h), and the pass "Cube"
// draws the RenderView's instances.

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

#include <imgui.h>

#include "SceneView.h"
#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Process.h"
#include "kay/platform/Window.h"
#include "kay/render/DebugPanel.h"
#include "kay/render/ImGuiRenderer.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Scene.h"

#ifndef KAY_CMAKE_COMMAND
#    error "KAY_CMAKE_COMMAND must name the cmake program (defined in sandbox/CMakeLists.txt)"
#endif
#ifndef KAY_BUILD_DIR
#    error "KAY_BUILD_DIR must name the build folder (defined in sandbox/CMakeLists.txt)"
#endif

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
using kay::platform::Process;
using kay::platform::Window;
using kay::platform::WindowDesc;
using kay::render::DebugPanel;
using kay::render::FrameFigures;
using kay::render::FrameRateLimit;
using kay::render::GraphTexture;
using kay::render::ImGuiRenderer;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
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
    "Usage: kay-sandbox [--frames N] [--no-vsync] [--fps-limit N|display] [--no-interface]\n"
    "                   [--resolution PERCENT] [--help]\n"
    "\n"
    "  --frames N      exit after N frames and print statistics of the frame, CPU and GPU times, and of\n"
    "                  the GPU and CPU time of each pass; exit code 1 if Vulkan reported validation or\n"
    "                  loader messages, or the video memory went over the budget simulated with\n"
    "                  KAY_VRAM_BUDGET_MB\n"
    "  --no-vsync      present as fast as possible instead of in step with the display\n"
    "  --fps-limit N|display\n"
    "                  begin at most N frames per second (10 to 1000), or as many as the refresh rate of\n"
    "                  the display; with --no-vsync it replaces vsync where the window system slows it\n"
    "                  down, as KWin does while the screen is shared\n"
    "  --no-interface  start with the ImGui interface hidden, as after F1\n"
    "  --resolution PERCENT\n"
    "                  draw the 3D image at PERCENT of each side of the window, from 25 to 100 (default\n"
    "                  100); the debug panel changes it too\n"
    "  --help          show this help and exit\n"
    "\n"
    "Controls: hold the right mouse button to look around; W A S D to move, Q and E to go down and up, "
    "Shift\n"
    "to go faster; Space brightens the background; Esc quits. The ImGui windows take the mouse and the\n"
    "keyboard while the cursor is over them or a text field is active; F1 hides and shows them. The debug\n"
    "panel changes vsync, the frame limit, anisotropy, the resolution of the 3D image and turns the pass\n"
    "\"Cube\" off. F5 rebuilds the shaders with the build folder the sandbox comes from and reloads the\n"
    "pipelines whose SPIR-V has changed; the panel shows the compiler's errors.\n";

// Pause after an iteration that drew nothing (minimized window, no swapchain image), so the loop does not
// spin. Drawn frames need no pause: vsync or the frame-rate limit paces the loop, or nothing does, on
// purpose, to measure.
constexpr std::chrono::milliseconds kIdleSleep{16};
// Frame times kept for the statistics of --frames, at most.
constexpr usize kMaxFrameTimes = 1'000'000;

// Camera controls.
constexpr f32 kLookRadiansPerPixel = 0.0025f; // about 0.14 degrees per pixel of mouse motion
constexpr f32 kMoveSpeed = 3.0f;              // meters per second
constexpr f32 kFastMoveSpeed = 12.0f;         // with Shift
// Longest time step the camera moves by: after a stall (a window drag, a breakpoint) it does not jump away.
constexpr f32 kMaxCameraStep = 0.1f;

// Format of the 3D image, the "hdr" format of ARCHITECTURE.md §5: the pass "Output" turns it into the
// backbuffer's (in M5 with tonemapping).
constexpr Format kSceneFormat = Format::Rgba16Float;
// The pass the debug panel can turn off: off, it only clears the 3D image.
constexpr std::string_view kCubePass = "Cube";
// The cube's number for the scene and the RenderView: the only mesh the sandbox draws.
constexpr u32 kCubeMesh = 0;
// Smallest value of --resolution.
constexpr u64 kMinResolutionPercent = 25;
// Height of the panel's box with the output of a failed shader build, in pixels.
constexpr f32 kShaderErrorsHeight = 200.0f;
static_assert(static_cast<f32>(kMinResolutionPercent) == RenderSettings::kMinResolutionScale * 100.0f);

struct Options
{
    u64 frameLimit = std::numeric_limits<u64>::max(); // default: run until the window closes
    bool vsync = true;
    bool interfaceShown = true;
    u64 resolutionPercent = 100; // RenderSettings::resolutionScale, in percent
    FrameRateLimit frameRateLimit = FrameRateLimit::Off;
    u32 customFrameRate = 60; // for FrameRateLimit::Custom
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
        if (argument == "--no-interface")
        {
            options.interfaceShown = false;
            continue;
        }
        if (argument == "--fps-limit")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --fps-limit needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            if (std::string_view(argv[i]) == "display")
            {
                options.frameRateLimit = FrameRateLimit::Display;
                continue;
            }
            const std::optional<u64> rate = parseCount(argv[i]);
            if (!rate || *rate < RenderSettings::kMinFrameRate || *rate > RenderSettings::kMaxFrameRate)
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid frame limit '%s': give 'display' or a number from %u to %u\n",
                    argv[i], static_cast<unsigned>(RenderSettings::kMinFrameRate),
                    static_cast<unsigned>(RenderSettings::kMaxFrameRate));
                return std::nullopt;
            }
            options.frameRateLimit = FrameRateLimit::Custom;
            options.customFrameRate = static_cast<u32>(*rate);
            continue;
        }
        if (argument == "--resolution")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --resolution needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> percent = parseCount(argv[i]);
            if (!percent || *percent < kMinResolutionPercent || *percent > 100)
            {
                std::fprintf(stderr, "kay-sandbox: invalid resolution '%s': give a percent from %u to 100\n",
                             argv[i], static_cast<unsigned>(kMinResolutionPercent));
                return std::nullopt;
            }
            options.resolutionPercent = *percent;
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
// the right button is held (`looking`); the keys move it only while ImGui does not want them (`keysFree`).
[[nodiscard]] FlyCameraInput flyInputFrom(const Input& input, bool looking, bool keysFree)
{
    const auto axis = [&input](Key negative, Key positive)
    {
        return (input.isKeyDown(positive) ? 1.0f : 0.0f) - (input.isKeyDown(negative) ? 1.0f : 0.0f);
    };
    FlyCameraInput fly;
    if (keysFree)
    {
        fly.move = Vec3(axis(Key::A, Key::D), axis(Key::Q, Key::E), axis(Key::S, Key::W));
    }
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

// Mirror of the push constants of shaders/fullscreen.slang: 4 bytes.
struct OutputPushConstants
{
    u32 sourceTexture = 0; // Device::textureIndex
};
static_assert(sizeof(OutputPushConstants) == 4, "must match PushConstants in shaders/fullscreen.slang");

// The GPU resources of the cube. The device destroys them when it goes.
struct Cube
{
    BufferHandle vertices;
    BufferHandle indices;
    u32 indexCount = 0;
    TextureHandle albedo;
    PipelineHandle pipeline;
};

// Uploads the cube and its texture and creates its pipeline from `shader`, read from `shaderPath`. Logs why
// and returns nullopt on failure.
[[nodiscard]] std::optional<Cube> createCube(Device& device, const kay::assets::Image& image,
                                             std::span<const std::byte> shader,
                                             const std::filesystem::path& shaderPath)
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
    pipelineDesc.shaderPath = shaderPath; // F5 reloads it
    pipelineDesc.colorFormats = {kSceneFormat};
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

// The pipeline of the pass "Output": a full-screen triangle that copies the 3D image onto the backbuffer.
[[nodiscard]] PipelineHandle createOutputPipeline(Device& device, std::span<const std::byte> shader,
                                                  const std::filesystem::path& shaderPath)
{
    kay::rhi::GraphicsPipelineDesc desc;
    desc.shader = shader;
    desc.shaderPath = shaderPath; // F5 reloads it
    desc.colorFormats = {device.backbufferFormat()};
    desc.cullMode = kay::rhi::CullMode::None;
    desc.debugName = "Output";
    return device.createGraphicsPipeline(desc);
}

// F5: rebuilds the shaders with the CMake and the build folder that built the sandbox, while the frames go
// on, then reloads the pipelines whose SPIR-V has changed (Device::reloadShaders), so the next frame draws
// with the new shaders. Only for development: where the build folder does not exist, F5 says so and does
// nothing else.
class ShaderReloader
{
public:
    // Starts the build (cmake --build <build folder> --target kay-shaders); nothing happens while one runs.
    void start()
    {
        if (m_build)
        {
            return;
        }
        std::error_code error;
        if (!std::filesystem::is_directory(KAY_BUILD_DIR, error))
        {
            m_status = "No build folder: F5 works only where the sandbox was built";
            kay::logWarn("Cannot rebuild the shaders: the build folder {} does not exist", KAY_BUILD_DIR);
            return;
        }
        const std::array<std::string, 5> arguments = {KAY_CMAKE_COMMAND, "--build", KAY_BUILD_DIR, "--target",
                                                      "kay-shaders"};
        m_build = Process::start(arguments);
        if (!m_build)
        {
            m_status = "Cannot run CMake: see the log";
            return;
        }
        kay::logInfo("Rebuilding the shaders");
        m_stopwatch.reset();
        m_errors.clear();
    }

    // Once per iteration, outside beginFrame and endFrame. When the build has ended, reloads the pipelines;
    // when it has failed, keeps the compiler's output for the panel, and the pipelines keep their shaders.
    void update(Device& device)
    {
        if (!m_build || !m_build->poll())
        {
            return;
        }
        const f64 seconds = m_stopwatch.elapsedSeconds();
        const int exitCode = m_build->exitCode();
        std::string output = m_build->output();
        m_build.reset();
        if (exitCode != 0)
        {
            kay::logError("The shader build failed (exit code {}) after {:.1f} s:\n{}", exitCode, seconds,
                          output);
            m_status = std::format("Build failed (exit code {}): the pipelines keep their shaders", exitCode);
            m_errors = std::move(output);
            return;
        }
        kay::logDebug("Shader build output:\n{}", output);
        const kay::rhi::ShaderReloadResult result = device.reloadShaders();
        m_status = std::format("Built in {:.1f} s: {} of {} pipelines reloaded", seconds, result.reloaded,
                               result.checked);
        if (result.failed > 0)
        {
            m_status += std::format(", {} kept their shader (see the log)", result.failed);
        }
        kay::logInfo("Shaders rebuilt in {:.1f} s: {} of {} pipelines reloaded, {} kept their shader",
                     seconds, result.reloaded, result.checked, result.failed);
    }

    // A section of the debug panel, inside its window: a button that does what F5 does, the state of the
    // last build and, after a failure, the compiler's output.
    void drawPanelSection()
    {
        if (!ImGui::CollapsingHeader("Shaders", ImGuiTreeNodeFlags_DefaultOpen))
        {
            return;
        }
        if (m_build)
        {
            ImGui::Text("Rebuilding the shaders... %.1f s", m_stopwatch.elapsedSeconds());
            return;
        }
        if (ImGui::Button("Rebuild (F5)"))
        {
            start();
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(m_status.data(), m_status.data() + m_status.size());
        if (!m_errors.empty())
        {
            ImGui::BeginChild("Shader build output", ImVec2(0.0f, kShaderErrorsHeight),
                              ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::TextUnformatted(m_errors.data(), m_errors.data() + m_errors.size());
            ImGui::EndChild();
        }
    }

private:
    std::optional<Process> m_build; // the running build
    kay::Stopwatch m_stopwatch;     // since the build started
    std::string m_status = "Not rebuilt yet";
    std::string m_errors; // output of the last build, when it failed
};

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
    kay::logInfo("{} over {} frames: mean {:.3f} ms, median {:.3f}, p95 {:.3f}, p99 {:.3f}, max {:.3f} ms{}",
                 what, count, mean, percentile(50.0), percentile(95.0), percentile(99.0), milliseconds.back(),
                 note);
    return mean;
}

// The times of one pass of the render graph, in milliseconds.
struct PassTimes
{
    std::string name;
    std::vector<f64> gpuMilliseconds; // its GPU timer, in the frames the GPU timed
    std::vector<f64> cpuMilliseconds; // RenderGraph::passCpuMilliseconds
};

// The times collected with --frames, kept for the statistics at exit.
struct FrameStatistics
{
    std::vector<f64> frameTimes;      // milliseconds between consecutive drawn frames
    std::vector<f64> cpuTimes;        // FrameTimings::cpuMilliseconds
    std::vector<f64> gpuTimes;        // FrameTimings::gpuMilliseconds, when the GPU can time its work
    std::vector<PassTimes> passTimes; // the passes, in order of appearance

    [[nodiscard]] PassTimes& pass(std::string_view name)
    {
        auto found = std::find_if(passTimes.begin(), passTimes.end(),
                                  [name](const PassTimes& times) { return times.name == name; });
        if (found == passTimes.end())
        {
            found = passTimes.insert(passTimes.end(), PassTimes{std::string(name), {}, {}});
        }
        return *found;
    }
};

// Statistics of the frame, CPU and GPU times, then the frame rate on screen and the one the machine could
// reach. `frameRateLimit` is the device's at exit, 0 without one.
void logFrameStatistics(FrameStatistics statistics, bool vsync, f64 frameRateLimit, bool gpuTimersSupported)
{
    const std::string pacing = frameRateLimit > 0.0 ? std::format(" (vsync {}, limit {:.0f} fps)",
                                                                  vsync ? "on" : "off", frameRateLimit)
                                                    : std::format(" (vsync {})", vsync ? "on" : "off");
    const f64 frameMean = logTimeStatistics("Frame time", std::move(statistics.frameTimes), pacing);
    const f64 cpuMean = logTimeStatistics("CPU time", std::move(statistics.cpuTimes));
    const f64 gpuMean = logTimeStatistics("GPU time", std::move(statistics.gpuTimes));
    for (PassTimes& pass : statistics.passTimes)
    {
        logTimeStatistics(std::format("GPU time of pass \"{}\"", pass.name), std::move(pass.gpuMilliseconds));
        logTimeStatistics(std::format("CPU time of pass \"{}\"", pass.name), std::move(pass.cpuMilliseconds));
    }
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

// "KayEngine Sandbox | 144 fps (4700 possible) | CPU 0.21 ms | GPU 0.05 ms | camera 1.6 1.3 2.4"
[[nodiscard]] std::string windowTitle(const FrameFigures& figures, const Vec3& cameraPosition)
{
    std::string title = std::format("KayEngine Sandbox | {:.0f} fps", figures.framesPerSecond);
    if (figures.timedFrames > 0)
    {
        title += std::format(" ({:.0f} possible) | CPU {:.2f} ms", figures.possibleFramesPerSecond,
                             figures.cpuMilliseconds);
        title += figures.hasGpuTime ? std::format(" | GPU {:.2f} ms", figures.gpuMilliseconds)
                                    : std::string(" | GPU n/a");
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

    // Read before the window opens, so a broken build does not flash an empty window on screen. The pipelines
    // remember the paths, so that F5 can reload them.
    const std::filesystem::path shaderFolder = platform->basePath() / "shaders";
    const std::filesystem::path meshShaderPath = shaderFolder / "mesh.spv";
    const std::filesystem::path outputShaderPath = shaderFolder / "fullscreen.spv";
    const std::filesystem::path imguiShaderPath = shaderFolder / "imgui.spv";
    const std::optional<std::vector<std::byte>> shader = kay::readBinaryFile(meshShaderPath);
    const std::optional<std::vector<std::byte>> outputShader = kay::readBinaryFile(outputShaderPath);
    const std::optional<std::vector<std::byte>> imguiShader = kay::readBinaryFile(imguiShaderPath);
    const std::optional<kay::assets::Image> image =
        kay::assets::loadImage(platform->basePath() / "content" / "textures" / "checker.png");
    if (!shader || !outputShader || !imguiShader || !image)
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

    // The settings the debug panel changes. Vsync, anisotropy and the frame-rate limit go to the device at
    // every iteration.
    RenderSettings settings;
    settings.vsync = options.vsync;
    settings.frameRateLimit = options.frameRateLimit;
    settings.customFrameRate = options.customFrameRate;
    settings.resolutionScale = static_cast<f32>(options.resolutionPercent) / 100.0f;
    settings.declarePass(kCubePass);

    // Declared after the window, so it is destroyed first: the Vulkan surface must go before the window does.
    DeviceDesc deviceDesc;
    deviceDesc.applicationName = "KayEngine Sandbox";
    deviceDesc.window = &*window;
    deviceDesc.vsync = settings.vsync;
    deviceDesc.anisotropy = settings.anisotropy;
    deviceDesc.frameRateLimit = settings.frameRateLimitFor(window->displayRefreshRate());
    const std::optional<std::filesystem::path> userData = platform->userDataPath();
    if (userData)
    {
        deviceDesc.pipelineCachePath = *userData / "pipeline-cache.bin";
    }
    std::optional<Device> device = Device::create(deviceDesc);
    if (!device)
    {
        return 1; // Device::create has already logged why
    }
    const std::optional<Cube> cube = createCube(*device, *image, *shader, meshShaderPath);
    const PipelineHandle outputPipeline = createOutputPipeline(*device, *outputShader, outputShaderPath);
    if (!cube || !outputPipeline)
    {
        return 1; // the device has already logged why
    }
    // The frame's passes, rebuilt every frame, and their temporary textures (the 3D image and its depth
    // buffer), kept between frames. The pool is declared after the device, so it goes first.
    RenderGraph graph;
    TexturePool texturePool(*device);
    // The debug interface, drawn over the cube into the backbuffer. Its windows keep their place between runs
    // in the user data folder. Declared after the device, so it goes first.
    kay::render::ImGuiRendererDesc imguiDesc;
    imguiDesc.shader = *imguiShader;
    imguiDesc.shaderPath = imguiShaderPath;
    imguiDesc.targetFormat = device->backbufferFormat();
    if (userData)
    {
        imguiDesc.settingsPath = *userData / "imgui.ini";
    }
    std::optional<ImGuiRenderer> imgui = ImGuiRenderer::create(*device, imguiDesc);
    if (!imgui)
    {
        return 1; // the device has already logged why
    }
    // F1 hides the interface: no ImGui frame and no "ImGui" pass, whose cost goes away with it. The debug
    // panel keeps measuring meanwhile, for the title.
    DebugPanel panel;
    bool interfaceShown = options.interfaceShown;
    // F5 and the panel's button start a shader build; one still running when the sandbox closes is stopped.
    ShaderReloader shaderReloader;

    // The scene: the cube, placed by a node at the origin, and the camera, which starts where it sees the
    // front, right and top faces of the cube. Every frame, what render draws is copied out of it into
    // renderView (SceneView.h), whose lists keep their memory.
    kay::scene::Scene scene;
    kay::scene::NodeDesc cubeNode;
    cubeNode.name = "Cube";
    static_cast<void>(scene.createMeshInstance(scene.createNode(cubeNode), kCubeMesh));
    Camera& camera = scene.camera();
    camera.position = Vec3(1.6f, 1.3f, 2.4f);
    camera.lookAt(Vec3(0.0f, 0.0f, 0.0f));
    kay::render::RenderView renderView;
    bool looking = false; // right mouse button held: relative mouse mode, the mouse turns the camera

    Input input;
    kay::Stopwatch clock;
    kay::Stopwatch imguiStopwatch; // time since the previous ImGui frame
    kay::Stopwatch frameStopwatch;
    // frameStopwatch measures the interval since the previous drawn frame, with no skipped frame in between.
    bool frameIntervalValid = false;
    kay::Stopwatch stepStopwatch;
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    u64 lastTimedFrame = 0; // FrameTimings::frameNumber of the last times taken into the statistics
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
        // The frame-rate limit's wait comes before the input is read, so it does not make the input older.
        device->waitForFrameRateLimit();
        platform->pumpEvents(*window, input);
        // F1 works even while ImGui has the keyboard, so the interface can always be hidden.
        if (input.wasKeyPressed(Key::F1))
        {
            interfaceShown = !interfaceShown;
        }
        // F5 too: it rebuilds the shaders while the frames go on, and the pipelines change between two
        // frames.
        if (input.wasKeyPressed(Key::F5))
        {
            shaderReloader.start();
        }
        shaderReloader.update(*device);
        // ImGui's wishes come from its previous frame: while a text field is active the keys are its, and the
        // mouse is its while the cursor is over one of its windows. A hidden interface wants nothing.
        const bool keyboardFree = !interfaceShown || !imgui->wantsKeyboard();
        if (keyboardFree && input.wasKeyPressed(Key::Escape))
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
        // Looking around starts with a press of the right button outside ImGui's windows and lasts while the
        // button is held.
        const bool startLooking = !looking && input.wasMouseButtonPressed(MouseButton::Right) &&
                                  input.isMouseButtonDown(MouseButton::Right) &&
                                  !(interfaceShown && imgui->wantsMouse());
        const bool stopLooking = looking && !input.isMouseButtonDown(MouseButton::Right);
        if (startLooking || stopLooking)
        {
            looking = startLooking;
            window->setRelativeMouseMode(looking); // logs on failure; the mouse then still turns the camera
        }
        kay::scene::applyFlyInput(camera, flyInputFrom(input, looking, keyboardFree), step);

        // The settings changed by the panel in the previous iteration: a new present mode takes effect in
        // this beginFrame, a new anisotropy waits for the GPU first, a new frame-rate limit applies from the
        // next iteration's wait. The display's refresh rate is asked every time: the window can move to
        // another display.
        kay::render::applyDeviceSettings(*device, settings, window->displayRefreshRate());
        // beginFrame decides whether there is anything to draw into: not while the window is minimized or has
        // zero size. Calling it at every iteration also keeps the pauses out of the CPU times.
        const bool drawing = device->beginFrame(window->pixelSize());
        if (drawing)
        {
            // The interface of this frame, first, so that the settings it changes apply to this frame; the
            // mouse is not ImGui's while it turns the camera. The camera's position goes into the panel.
            if (interfaceShown)
            {
                imgui->beginFrame(input, {window->size(), window->pixelSize(),
                                          static_cast<f32>(imguiStopwatch.elapsedSeconds()), !looking});
                imguiStopwatch.reset();
                panel.draw(*device, settings);
                if (ImGui::Begin(DebugPanel::kWindowName))
                {
                    ImGui::Text("Camera %.1f %.1f %.1f", static_cast<f64>(camera.position.x),
                                static_cast<f64>(camera.position.y), static_cast<f64>(camera.position.z));
                    shaderReloader.drawPanelSection();
                }
                ImGui::End();
            }

            // A slow cycle through dark colors shows that frames keep coming; Space brightens it, a visible
            // check that keyboard input reaches the loop. Linear values: the sRGB swapchain encodes them.
            const auto phase = static_cast<f32>(clock.elapsedSeconds()) * 0.5f;
            const f32 brightness = keyboardFree && input.isKeyDown(Key::Space) ? 3.0f : 1.0f;
            const std::array<f32, 4> background = {
                brightness * (0.02f + 0.015f * (1.0f + std::sin(phase))),
                brightness * (0.02f + 0.015f * (1.0f + std::sin(phase + 2.1f))),
                brightness * (0.04f + 0.015f * (1.0f + std::sin(phase + 4.2f))), 1.0f};

            // The 3D image has the backbuffer's proportions, at the resolution of the settings: the
            // projection takes the backbuffer's aspect, so the stretched image keeps the right shape.
            const Extent2D outputSize = device->backbufferSize();
            const Extent2D sceneSize = settings.sceneExtent(outputSize);
            const f32 aspect = static_cast<f32>(outputSize.width) / static_cast<f32>(outputSize.height);
            scene.updateTransforms();
            kay::sandbox::fillRenderView(scene, aspect, renderView);
            const kay::math::Mat4 clipFromWorld = renderView.camera.projection * renderView.camera.view;

            // The 3D image and its depth buffer are temporary textures of the graph: the pool keeps them
            // between frames and replaces them when the size changes. The graph also times each pass and
            // labels it for RenderDoc.
            graph.clear();
            const GraphTexture backbuffer = graph.importTexture(
                device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
            const GraphTexture sceneImage =
                graph.createTexture({sceneSize.width, sceneSize.height, kSceneFormat, {}, "Scene"});
            const GraphTexture depth =
                graph.createTexture({sceneSize.width, sceneSize.height, Format::D32Float, {}, "Depth"});
            // Turned off, the pass only clears the image: "Output" still needs it.
            kay::render::PassBuilder cubePass = graph.addPass(kCubePass);
            cubePass.colorAttachment(sceneImage, kay::rhi::LoadOp::Clear, background)
                .depthAttachment(depth, kay::rhi::LoadOp::Clear);
            if (settings.isPassEnabled(kCubePass))
            {
                cubePass.execute(
                    [&device, &cube, &renderView, &clipFromWorld](CommandList& commands)
                    {
                        commands.bindPipeline(cube->pipeline);
                        commands.bindIndexBuffer(cube->indices);
                        MeshPushConstants constants;
                        constants.vertices = device->bufferAddress(cube->vertices);
                        constants.albedoTexture = device->textureIndex(cube->albedo);
                        // Every instance of the cube in the view: the sandbox's scene has one, at the origin.
                        for (const kay::render::RenderInstance& instance : renderView.instances)
                        {
                            if (instance.mesh != kCubeMesh)
                            {
                                continue;
                            }
                            constants.clipFromObject = clipFromWorld * instance.world;
                            commands.pushConstants(constants);
                            commands.drawIndexed(cube->indexCount);
                        }
                    });
            }
            // Every pixel of the backbuffer is written: its old contents are not needed.
            graph.addPass("Output")
                .read(sceneImage)
                .colorAttachment(backbuffer, kay::rhi::LoadOp::DontCare)
                .execute(
                    [&device, &graph, sceneImage, outputPipeline](CommandList& commands)
                    {
                        commands.bindPipeline(outputPipeline);
                        commands.pushConstants(
                            OutputPushConstants{device->textureIndex(graph.texture(sceneImage))});
                        commands.draw(3);
                    });
            if (interfaceShown)
            {
                imgui->addPass(graph, backbuffer);
            }
            CommandList commands = device->commandList();
            if (!graph.execute(texturePool, commands))
            {
                return 1; // the graph has already logged why
            }
            device->endFrame();
            // Text arrives only while an ImGui text field wants it: elsewhere the keys are the camera's.
            window->setTextInput(interfaceShown && imgui->wantsTextInput());

            // A pause, such as a minimized window, is not a frame time: the interval counts only when no
            // frame was skipped since the previous drawn one. The first interval also holds the start-up.
            if (collectStatistics && frameIntervalValid && statistics.frameTimes.size() < kMaxFrameTimes)
            {
                statistics.frameTimes.push_back(frameStopwatch.elapsedMilliseconds());
                for (u32 pass = 0; pass < graph.passCount(); ++pass)
                {
                    statistics.pass(graph.passName(pass))
                        .cpuMilliseconds.push_back(graph.passCpuMilliseconds(pass));
                }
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
            // The first frame also creates the swapchain: left out, like its frame time.
            if (collectStatistics && timings.frameNumber > 1 && statistics.cpuTimes.size() < kMaxFrameTimes)
            {
                statistics.cpuTimes.push_back(timings.cpuMilliseconds);
                if (timings.gpuTimesAvailable)
                {
                    statistics.gpuTimes.push_back(timings.gpuMilliseconds);
                    for (const kay::rhi::GpuTimerResult& timer : timings.timers)
                    {
                        statistics.pass(timer.name).gpuMilliseconds.push_back(timer.milliseconds);
                    }
                }
            }
        }

        // The panel measures even while the interface is hidden: its figures go into the title every second.
        if (panel.update(*device, drawing ? &graph : nullptr))
        {
            window->setTitle(windowTitle(panel.figures(), camera.position));
        }
        ++frameCount;
    }

    kay::logInfo("Exiting after {} frames, {} drawn", frameCount, drawnFrames);
    logFrameStatistics(std::move(statistics), device->isVsyncEnabled(), device->frameRateLimit(),
                       device->gpuTimersSupported());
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
