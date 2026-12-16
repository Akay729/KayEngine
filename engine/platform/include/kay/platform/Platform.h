// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Version.h"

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
};

// Owns the SDL video subsystem. Create one per process, before any Window, and destroy it after every Window.
// Main thread only (SDL requirement).
class Platform
{
public:
    // Initializes SDL video; logs the reason and returns nullopt on failure. One instance per process.
    [[nodiscard]] static std::optional<Platform> create(const PlatformDesc& desc);
    // Calls SDL_Quit() if this instance initialized SDL.
    ~Platform();
    Platform(Platform&& other) noexcept;
    Platform& operator=(Platform&& other) noexcept;
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // Calls input.beginFrame(), then drains the SDL event queue into the window and input state.
    void pumpEvents(Window& window, Input& input);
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

    bool m_initialized = false;
    std::filesystem::path m_basePath;
    std::string m_organization;
    std::string m_appName;
    std::string m_videoDriver;
};

} // namespace kay::platform
