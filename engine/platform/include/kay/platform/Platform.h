// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/core/Version.h"
#include "kay/platform/Gamepad.h"

struct SDL_Gamepad;

namespace kay::platform
{

class Window;
class Input;

// Application metadata handed to SDL before initialization; desktop environments use it to identify the app.
struct PlatformDesc
{
    // With appName, names the folder of userDataPath(): keep both stable once chosen, and use only letters,
    // digits and spaces.
    std::string organization = "KayEngine";
    std::string appName = "KayEngine";
    std::string appVersion{versionString()};
    std::string appIdentifier = "kayengine";
    // SDL video driver, e.g. "offscreen" to run without a display (tests). Empty: SDL picks one. The
    // SDL_VIDEO_DRIVER environment variable takes precedence either way.
    std::string videoDriver;
    // Whether the system's request to end (SIGINT, as Ctrl+C in a terminal, and SIGTERM) only asks the window
    // to close, which the program sees in pumpEvents. false for a program that never calls it, and would go
    // on for ever: then the request ends it at once.
    bool endsThroughEvents = true;
};

// Owns SDL: its video and its gamepads. Create one per process, before any Window, and destroy it after every
// Window. Main thread only (SDL requirement).
class Platform
{
public:
    // Initializes SDL; logs the reason and returns nullopt on failure. Gamepads that cannot be used are a
    // warning only. One instance per process.
    [[nodiscard]] static std::optional<Platform> create(const PlatformDesc& desc);
    // Calls SDL_Quit() if this instance initialized SDL.
    ~Platform();
    Platform(Platform&& other) noexcept;
    Platform& operator=(Platform&& other) noexcept;
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // Calls input.beginFrame(), then drains the SDL event queue into the window and input state. The gamepads
    // that are connected already arrive with the first call, as those connected later do: keep one Input for
    // the whole program. While the window does not have the keyboard, its gamepads are still.
    void pumpEvents(Window& window, Input& input);
    // Makes a gamepad rumble for `seconds`, in place of what it was doing: `low` is the strength of the slow,
    // strong motor and `high` that of the fast, light one, from 0 to 1. False when it is not connected or
    // cannot (GamepadInfo::canRumble).
    bool rumble(GamepadId gamepad, f32 low, f32 high, f32 seconds);
    // Executable directory (SDL_GetBasePath; may end with a separator), where shaders and content live.
    [[nodiscard]] const std::filesystem::path& basePath() const;
    // Folder where the program may write its own files (settings, saves, caches), unique per user and per
    // application: for example ~/.local/share/<organization>/<appName>/ on Linux and
    // %APPDATA%\<organization>\<appName>\ on Windows (SDL_GetPrefPath). Created on the first call; nullopt
    // (logged) when it cannot be.
    [[nodiscard]] std::optional<std::filesystem::path> userDataPath() const;
    // The same folder for the organization and appName of `desc`, also before create(): for example to open a
    // log file before anything is logged (kay::LogFile).
    [[nodiscard]] static std::optional<std::filesystem::path> userDataPath(const PlatformDesc& desc);
    // Name of the active SDL video driver, e.g. "wayland", "x11" or "windows".
    [[nodiscard]] std::string_view videoDriver() const;

private:
    Platform() = default;
    void openGamepad(GamepadId id, Input& input);
    void closeGamepad(GamepadId id, Input& input);
    // Closes the gamepads and SDL, if this instance owns them.
    void shutDown();

    bool m_initialized = false;
    std::vector<SDL_Gamepad*> m_gamepads; // open: only those send events
    std::filesystem::path m_basePath;
    std::string m_organization;
    std::string m_appName;
    std::string m_videoDriver;
};

} // namespace kay::platform
