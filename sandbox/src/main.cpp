// SPDX-License-Identifier: MIT
// KayEngine sandbox: checks that the compiled shaders are in place, opens a window and runs the main loop,
// which clears the window with Vulkan every frame.

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Buffer.h"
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
using kay::rhi::Device;
using kay::rhi::DeviceDesc;

constexpr const char* kUsage =
    "Usage: kay-sandbox [--frames N] [--no-vsync] [--help]\n"
    "\n"
    "  --frames N  exit after N frames; exit code 1 if Vulkan reported validation or loader messages, or "
    "the\n"
    "              video memory went over the budget simulated with KAY_VRAM_BUDGET_MB\n"
    "  --no-vsync  present as fast as possible instead of in step with the display\n"
    "  --help      show this help and exit\n";

// Pause after an iteration that drew nothing (minimized window, no swapchain image), so the loop does not
// spin. Drawn frames need no pause: presenting with vsync paces the loop.
constexpr std::chrono::milliseconds kIdleSleep{16};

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

// The M0 toolchain check: the build must have compiled fullscreen.slang to SPIR-V next to the executable.
[[nodiscard]] bool checkShaderBinary(const std::filesystem::path& path)
{
    const std::optional<std::vector<std::byte>> bytes = kay::readBinaryFile(path);
    if (!bytes)
    {
        return false; // readBinaryFile has already logged why
    }

    constexpr u32 kSpirvMagic = 0x07230203;
    constexpr usize kSpirvHeaderSize = 20; // five words: magic, version, generator, id bound, schema
    const usize size = bytes->size();
    if (size < kSpirvHeaderSize || size % sizeof(u32) != 0)
    {
        kay::logError("{} is not a SPIR-V module ({} bytes)", kay::toUtf8String(path), size);
        return false;
    }

    // memcpy is the defined way to read a word out of a byte buffer. Words are read in host byte order
    // (little endian on every supported platform): a module with the other byte order fails the magic check.
    u32 magic = 0;
    std::memcpy(&magic, bytes->data(), sizeof(magic));
    if (magic != kSpirvMagic)
    {
        kay::logError("{} is not a SPIR-V module (magic {:#010x})", kay::toUtf8String(path), magic);
        return false;
    }

    u32 version = 0;
    std::memcpy(&version, bytes->data() + sizeof(magic), sizeof(version));
    kay::logInfo("Loaded shader {} ({} bytes, SPIR-V {}.{})", kay::toUtf8String(path.filename()), size,
                 (version >> 16) & 0xFFu, (version >> 8) & 0xFFu);
    return true;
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

    // Checked before the window opens, so a broken build does not flash an empty window on screen.
    if (!checkShaderBinary(platform->basePath() / "shaders" / "fullscreen.spv"))
    {
        return 1;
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
    std::optional<Device> device = Device::create(deviceDesc);
    if (!device)
    {
        return 1; // Device::create has already logged why
    }

    Input input;
    kay::Stopwatch clock;
    kay::Stopwatch titleStopwatch;
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    u32 framesSinceTitleUpdate = 0;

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
            // A slow cycle through dark colors shows that frames keep coming; Space brightens it, a visible
            // check that keyboard input reaches the loop. Linear values: the sRGB swapchain encodes them.
            const auto phase = static_cast<f32>(clock.elapsedSeconds()) * 0.5f;
            const f32 brightness = input.isKeyDown(Key::Space) ? 3.0f : 1.0f;
            const f32 red = brightness * (0.02f + 0.015f * (1.0f + std::sin(phase)));
            const f32 green = brightness * (0.02f + 0.015f * (1.0f + std::sin(phase + 2.1f)));
            const f32 blue = brightness * (0.04f + 0.015f * (1.0f + std::sin(phase + 4.2f)));
            device->clearBackbuffer(red, green, blue);
            device->endFrame();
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
    device->waitIdle();
    const kay::rhi::MemoryStats memory = device->memoryStats();
    constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;
    kay::logInfo("Video memory: {:.1f} MiB used in {:.1f} MiB reserved, budget {:.0f} MiB{}; {} buffers",
                 static_cast<f64>(memory.videoMemoryUsed) / kBytesPerMiB,
                 static_cast<f64>(memory.videoMemoryReserved) / kBytesPerMiB,
                 static_cast<f64>(memory.videoMemoryBudget) / kBytesPerMiB,
                 memory.budgetSimulated ? " (simulated)" : "", memory.liveBuffers);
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
