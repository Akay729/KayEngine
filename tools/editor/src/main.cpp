// SPDX-License-Identifier: MIT
// kay-editor: opens a level, shows it as the game draws it, and saves it. The editor itself is in Editor.h;
// here are the command line, the window and the loop.

#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "Editor.h"
#include "kay/core/CrashHandler.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/LogFile.h"
#include "kay/core/LogHistory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/core/Version.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"

namespace
{

using kay::u32;
using kay::u64;
using kay::usize;
using kay::editor::Editor;
using kay::platform::Extent2D;

constexpr u64 kNoLimit = std::numeric_limits<u64>::max();
constexpr u32 kMaxWindowSize = 16384;
constexpr std::chrono::milliseconds kIdleSleep{10}; // between two looks at a minimized window

constexpr std::string_view kUsage =
    R"(kay-editor [options]
  --level NAME|FILE     opens a level: "room" is levels/room.level.json in the content folder. Without it, the
                        one that was open the last time
  --play                plays the level at once, as the button Play does
  --content FOLDER      the content folder, whose .cooked has what kay-cook made of it; that of the repository
                        unless it says otherwise
  --window WxH          the size of the window, 1600x900 unless it says otherwise
  --frames N            leaves after N frames. What the user has chosen is then neither read nor written
  --capture FILE        writes the last frame, windows included, to a PPM file: with --frames. The window of
                        the program stays black
  --set NAME=VALUE      a variable of the engine, as in the console; it can be repeated
  --version             writes the version, and leaves
  --help                writes this, and leaves
)";

struct Options
{
    std::string level;
    std::filesystem::path content = KAY_CONTENT_DIR;
    u32 windowWidth = 1600;
    u32 windowHeight = 900;
    u64 frameLimit = kNoLimit;
    std::filesystem::path capturePath;
    std::vector<std::pair<std::string, std::string>> variables;
    bool play = false;
    bool showVersion = false;
    bool showHelp = false;
};

template <typename Number>
[[nodiscard]] std::optional<Number> parseNumber(std::string_view text)
{
    Number number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

// nullopt, after writing why, when the options are not right.
[[nodiscard]] std::optional<Options> parseOptions(std::span<char* const> arguments)
{
    Options options;
    for (usize i = 0; i < arguments.size(); ++i)
    {
        const std::string_view name = arguments[i];
        if (name == "--version" || name == "--help" || name == "--play")
        {
            options.showVersion |= name == "--version";
            options.showHelp |= name == "--help";
            options.play |= name == "--play";
            continue;
        }
        if (i + 1 == arguments.size())
        {
            kay::logError("'{}' is not an option, or has no value\n{}", name, kUsage);
            return std::nullopt;
        }
        const std::string_view value = arguments[++i];
        bool understood = true;
        if (name == "--level")
        {
            options.level = value;
        }
        else if (name == "--content")
        {
            options.content = value;
        }
        else if (name == "--capture")
        {
            options.capturePath = value;
        }
        else if (name == "--frames")
        {
            const std::optional<u64> frames = parseNumber<u64>(value);
            options.frameLimit = frames.value_or(0);
            understood = frames.has_value();
        }
        else if (name == "--window")
        {
            const usize cross = value.find('x');
            const auto width = parseNumber<u32>(value.substr(0, cross));
            const auto height =
                cross == std::string_view::npos ? std::nullopt : parseNumber<u32>(value.substr(cross + 1));
            options.windowWidth = width.value_or(0);
            options.windowHeight = height.value_or(0);
            understood = options.windowWidth > 0 && options.windowWidth <= kMaxWindowSize &&
                         options.windowHeight > 0 && options.windowHeight <= kMaxWindowSize;
        }
        else if (name == "--set")
        {
            const usize equals = value.find('=');
            understood = equals != std::string_view::npos && equals > 0;
            if (understood)
            {
                options.variables.emplace_back(value.substr(0, equals), value.substr(equals + 1));
            }
        }
        else
        {
            kay::logError("'{}' is not an option\n{}", name, kUsage);
            return std::nullopt;
        }
        if (!understood)
        {
            kay::logError("'{} {}' is not right\n{}", name, value, kUsage);
            return std::nullopt;
        }
    }
    if (!options.capturePath.empty() && options.frameLimit == kNoLimit)
    {
        kay::logError("--capture goes with --frames");
        return std::nullopt;
    }
    return options;
}

// The file of a level: the one given, or the level with that name among those of the content.
[[nodiscard]] std::filesystem::path levelPath(const std::string& argument,
                                              const std::filesystem::path& levelFolder)
{
    const std::filesystem::path given(argument);
    std::error_code error;
    return std::filesystem::is_regular_file(given, error)
               ? given
               : levelFolder / (argument + std::string(kay::scene::kLevelFileSuffix));
}

// Writes `texture`, of the format of the backbuffer, to `path` as a binary PPM. False, after logging why,
// when it cannot.
[[nodiscard]] bool writeCapture(kay::rhi::Device& device, kay::rhi::TextureHandle texture, Extent2D size,
                                const std::filesystem::path& path)
{
    using kay::rhi::Format;
    const Format format = device.backbufferFormat();
    if (format != Format::Rgba8Srgb && format != Format::Bgra8Srgb)
    {
        kay::logError("--capture does not know the format of the images of this window");
        return false;
    }
    const std::optional<std::vector<std::byte>> pixels = device.readTexture(texture, 0);
    if (!pixels)
    {
        return false; // already logged why
    }
    const std::string header = std::format("P6\n{} {}\n255\n", size.width, size.height);
    std::vector<std::byte> file(header.size());
    std::memcpy(file.data(), header.data(), header.size());
    file.reserve(header.size() + usize{size.width} * size.height * 3);
    const usize red = format == Format::Bgra8Srgb ? 2 : 0;
    for (usize pixel = 0; pixel + 4 <= pixels->size(); pixel += 4)
    {
        file.push_back((*pixels)[pixel + red]);
        file.push_back((*pixels)[pixel + 1]);
        file.push_back((*pixels)[pixel + 2 - red]);
    }
    return kay::writeBinaryFile(path, file);
}

[[nodiscard]] int runEditor(const Options& options)
{
    kay::platform::PlatformDesc platformDesc;
    platformDesc.appName = "KayEngine Editor";
    platformDesc.appIdentifier = "kayengine.editor";
    const std::optional<std::filesystem::path> userData = kay::platform::Platform::userDataPath(platformDesc);
    std::optional<kay::LogFile> logFile;
    if (userData)
    {
        logFile = kay::LogFile::open(*userData / "kay-editor.log");
    }
    const std::optional<kay::CrashHandler> crashHandler =
        kay::CrashHandler::install(logFile ? logFile->path() : std::filesystem::path{});
    const std::optional<kay::LogHistory> logHistory = kay::LogHistory::create();
    if (!logHistory)
    {
        return 1; // already logged why
    }
    kay::logInfo("KayEngine {} editor, commit {}", kay::versionString(), kay::buildCommit());

    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(platformDesc);
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    if (!platform || !jobs)
    {
        return 1; // already logged why
    }
    kay::io::FileSystem files;
    const bool userMounted = userData && files.mount("user", *userData, kay::io::MountAccess::ReadWrite);
    const bool remember = userMounted && options.frameLimit == kNoLimit;
    if (!files.mount("content", options.content) || !files.mount("editor", platform->basePath() / "content"))
    {
        return 1; // already logged why
    }

    kay::platform::WindowDesc windowDesc;
    windowDesc.title = "KayEngine Editor";
    windowDesc.width = options.windowWidth;
    windowDesc.height = options.windowHeight;
    std::optional<kay::platform::Window> window = kay::platform::Window::create(*platform, windowDesc);
    if (!window)
    {
        return 1; // already logged why
    }
    kay::rhi::DeviceDesc deviceDesc;
    deviceDesc.applicationName = "KayEngine Editor";
    deviceDesc.window = &*window;
    if (userData)
    {
        deviceDesc.pipelineCachePath = *userData / "pipeline-cache.bin";
    }
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(deviceDesc);
    if (!device)
    {
        return 1; // already logged why
    }

    const kay::physics::PhysicsLibrary physicsLibrary; // for who plays the level
    kay::editor::EditorDesc editorDesc;
    editorDesc.device = &*device;
    editorDesc.window = &*window;
    editorDesc.files = &files;
    editorDesc.jobs = &*jobs;
    editorDesc.log = &*logHistory;
    editorDesc.shaderFolder = platform->basePath() / "shaders";
    editorDesc.levelFolder = options.content / "levels";
    editorDesc.bakeTools = {KAY_COOK_COMMAND, KAY_BAKE_COMMAND, options.content};
    editorDesc.remember = remember;
    if (remember)
    {
        editorDesc.layoutPath = *userData / "editor.ini";
    }
    const std::unique_ptr<Editor> editor = Editor::create(editorDesc);
    if (!editor)
    {
        return 1; // already logged why
    }
    for (const auto& [name, value] : options.variables)
    {
        const kay::CVarReply reply = editor->variables().setFromText(name, value);
        if (!reply.succeeded)
        {
            kay::logError("--set {}={}: {}", name, value, reply.text);
            return 1;
        }
    }
    if (options.level.empty())
    {
        editor->openLastLevel(); // the first time there is none
    }
    else if (!editor->openLevel(levelPath(options.level, editorDesc.levelFolder)))
    {
        return 1; // already logged why
    }
    if (options.play)
    {
        editor->startPlaying();
    }

    kay::render::RenderGraph graph;
    kay::render::TexturePool texturePool(*device);
    // With --capture the frame ends here, since the images of the window cannot be read.
    const bool capturing = !options.capturePath.empty();
    kay::rhi::TextureHandle captured;
    Extent2D capturedSize;
    kay::platform::Input input;
    kay::Stopwatch stopwatch;
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    while (!editor->wantsToQuit() && frameCount < options.frameLimit)
    {
        device->waitForFrameRateLimit();
        platform->pumpEvents(*window, input);
        const u64 frameNanoseconds = stopwatch.elapsedNanoseconds();
        stopwatch.reset();
        editor->update(input, frameNanoseconds);

        const bool drawing = device->beginFrame(window->pixelSize());
        if (drawing)
        {
            graph.clear();
            const Extent2D size = device->backbufferSize();
            const kay::render::GraphTexture backbuffer = graph.importTexture(
                device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
            kay::render::GraphTexture target = backbuffer;
            if (capturing)
            {
                if (!captured || size != capturedSize)
                {
                    device->destroyTexture(captured);
                    kay::rhi::TextureDesc desc;
                    desc.width = size.width;
                    desc.height = size.height;
                    desc.format = device->backbufferFormat();
                    desc.usage = kay::rhi::TextureUsage::ColorAttachment | kay::rhi::TextureUsage::CopySource;
                    desc.debugName = "Capture";
                    captured = device->createTexture(desc);
                    capturedSize = size;
                    if (!captured)
                    {
                        return 1; // already logged why
                    }
                }
                target = graph.importTexture(captured, kay::rhi::TextureState::ColorAttachment, "Capture");
                graph.addPass("Black").colorAttachment(backbuffer, kay::rhi::LoadOp::Clear);
            }
            kay::render::ImGuiFrameDesc frame;
            frame.displaySize = window->size();
            frame.pixelSize = window->pixelSize();
            if (!editor->addPasses(graph, target, input, frame))
            {
                return 1; // already logged why
            }
            kay::rhi::CommandList commands = device->commandList();
            const kay::render::RenderSettings& settings = editor->settings();
            const kay::render::GraphRecording recording{settings.recording.parallel ? &*jobs : nullptr,
                                                        settings.recording.minDrawsPerPart};
            if (!graph.execute(texturePool, commands, recording))
            {
                return 1; // already logged why
            }
            device->endFrame();
            KAY_PROFILE_FRAME();
            ++drawnFrames;
        }
        else
        {
            std::this_thread::sleep_for(kIdleSleep);
        }
        editor->endFrame(drawing ? &graph : nullptr);
        ++frameCount;
    }
    device->waitIdle();
    kay::logInfo("Exiting after {} frames, {} drawn", frameCount, drawnFrames);

    bool failed = false;
    if (capturing)
    {
        failed = !captured || !writeCapture(*device, captured, capturedSize, options.capturePath);
        device->destroyTexture(captured);
    }
    // Zero messages is part of the definition of done, as for the sandbox.
    const u32 validationMessages = device->validationMessageCount();
    if (validationMessages > 0)
    {
        kay::logError("The Vulkan validation or the loader reported {} messages", validationMessages);
        failed = true;
    }
    return failed ? 1 : 0;
}

} // namespace

int main(int argc, char** argv)
{
    const std::optional<Options> options = parseOptions(std::span(argv, static_cast<usize>(argc)).subspan(1));
    if (!options)
    {
        return 2;
    }
    if (options->showHelp)
    {
        kay::logInfo("{}", kUsage);
        return 0;
    }
    if (options->showVersion)
    {
        kay::logInfo("KayEngine {} editor, commit {}", kay::versionString(), kay::buildCommit());
        return 0;
    }
    return runEditor(*options);
}
