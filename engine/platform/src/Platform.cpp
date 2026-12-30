// SPDX-License-Identifier: MIT
#include "kay/platform/Platform.h"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_version.h>
#include <SDL3/SDL_video.h>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/platform/Window.h"

namespace kay::platform
{
namespace
{

// Key values are USB HID usage IDs, exactly like SDL scancodes, so key events need no lookup table.
// These checks turn any mismatch into a build error (the first and last key of every group, plus the bounds).
[[nodiscard]] constexpr bool sameCode(SDL_Scancode scancode, Key key)
{
    return static_cast<u32>(scancode) == static_cast<u32>(key);
}

static_assert(sameCode(SDL_SCANCODE_A, Key::A));
static_assert(sameCode(SDL_SCANCODE_Z, Key::Z));
static_assert(sameCode(SDL_SCANCODE_1, Key::Num1));
static_assert(sameCode(SDL_SCANCODE_0, Key::Num0));
static_assert(sameCode(SDL_SCANCODE_RETURN, Key::Enter));
static_assert(sameCode(SDL_SCANCODE_ESCAPE, Key::Escape));
static_assert(sameCode(SDL_SCANCODE_SPACE, Key::Space));
static_assert(sameCode(SDL_SCANCODE_BACKSLASH, Key::Backslash));
static_assert(sameCode(SDL_SCANCODE_SEMICOLON, Key::Semicolon));
static_assert(sameCode(SDL_SCANCODE_CAPSLOCK, Key::CapsLock));
static_assert(sameCode(SDL_SCANCODE_F1, Key::F1));
static_assert(sameCode(SDL_SCANCODE_F12, Key::F12));
static_assert(sameCode(SDL_SCANCODE_PRINTSCREEN, Key::PrintScreen));
static_assert(sameCode(SDL_SCANCODE_UP, Key::Up));
static_assert(sameCode(SDL_SCANCODE_NONUSHASH, Key::NonUsHash));
static_assert(sameCode(SDL_SCANCODE_NUMLOCKCLEAR, Key::NumLock));
static_assert(sameCode(SDL_SCANCODE_KP_ENTER, Key::KeypadEnter));
static_assert(sameCode(SDL_SCANCODE_KP_1, Key::Keypad1));
static_assert(sameCode(SDL_SCANCODE_KP_9, Key::Keypad9));
static_assert(sameCode(SDL_SCANCODE_KP_0, Key::Keypad0));
static_assert(sameCode(SDL_SCANCODE_KP_PERIOD, Key::KeypadPeriod));
static_assert(sameCode(SDL_SCANCODE_NONUSBACKSLASH, Key::NonUsBackslash));
static_assert(sameCode(SDL_SCANCODE_APPLICATION, Key::Menu));
static_assert(sameCode(SDL_SCANCODE_LCTRL, Key::LeftCtrl));
static_assert(sameCode(SDL_SCANCODE_RGUI, Key::RightSuper));
static_assert(static_cast<u32>(SDL_SCANCODE_COUNT) == kKeyCount);
static_assert(static_cast<u32>(SDL_BUTTON_X2) == kMouseButtonCount);

// SDL numbers mouse buttons from 1; buttons past X2 are not tracked.
[[nodiscard]] std::optional<MouseButton> toMouseButton(u8 sdlButton)
{
    switch (sdlButton)
    {
        case SDL_BUTTON_LEFT:
            return MouseButton::Left;
        case SDL_BUTTON_MIDDLE:
            return MouseButton::Middle;
        case SDL_BUTTON_RIGHT:
            return MouseButton::Right;
        case SDL_BUTTON_X1:
            return MouseButton::X1;
        case SDL_BUTTON_X2:
            return MouseButton::X2;
        default:
            return std::nullopt;
    }
}

// SDL reports sizes as int; a negative value never describes a real surface.
[[nodiscard]] Extent2D toExtent(int width, int height)
{
    return Extent2D{static_cast<u32>(std::max(width, 0)), static_cast<u32>(std::max(height, 0))};
}

// Assets are looked up next to the executable, so the program works from any working directory.
[[nodiscard]] std::filesystem::path queryBasePath()
{
    // UTF-8, owned and cached by SDL: copy, never free. Going through char8_t keeps it correct on Windows.
    if (const char* const utf8Path = SDL_GetBasePath())
    {
        return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(utf8Path)));
    }

    logWarn("SDL_GetBasePath failed ({}); using the working directory instead", SDL_GetError());
    std::error_code error;
    std::filesystem::path workingDirectory = std::filesystem::current_path(error);
    if (error)
    {
        logError("Cannot determine the working directory: {}", error.message());
        return {};
    }
    return workingDirectory;
}

} // namespace

std::optional<Platform> Platform::create(const PlatformDesc& desc)
{
    KAY_PROFILE_ZONE("Start platform");
    // The destructor calls SDL_Quit(), which would pull SDL out from under a second live instance.
    KAY_ASSERT_MSG(SDL_WasInit(SDL_INIT_VIDEO) == 0u, "Only one kay::platform::Platform may exist at a time");

    // Must precede SDL_Init: SDL documents that some of this state is fixed once initialization has read it.
    if (!SDL_SetAppMetadata(desc.appName.c_str(), desc.appVersion.c_str(), desc.appIdentifier.c_str()))
    {
        logWarn("SDL_SetAppMetadata failed: {}", SDL_GetError());
    }

    // A normal-priority hint, so the SDL_VIDEO_DRIVER environment variable still wins: tests that ask for the
    // offscreen driver can be pointed at a real display without recompiling. Reset when empty, so a hint left
    // by an earlier Platform in the same process does not leak into this one.
    if (desc.videoDriver.empty())
    {
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    }
    else if (!SDL_SetHint(SDL_HINT_VIDEO_DRIVER, desc.videoDriver.c_str()))
    {
        // Expected when the environment variable is set: SDL reports that it takes priority.
        logDebug("Video driver '{}' not requested: {}", desc.videoDriver, SDL_GetError());
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        logError("SDL_Init failed: {}", SDL_GetError());
        SDL_Quit(); // releases whatever SDL set up before failing; documented as safe after a failed init
        return std::nullopt;
    }

    Platform platform;
    platform.m_initialized = true; // from here on the destructor owns the SDL_Quit()

    const char* const driver = SDL_GetCurrentVideoDriver();
    platform.m_videoDriver = driver != nullptr ? driver : "unknown";

    const int version = SDL_GetVersion(); // the library actually loaded, not the headers compiled against
    logInfo("SDL {}.{}.{}, video driver: {}", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version),
            SDL_VERSIONNUM_MICRO(version), platform.m_videoDriver);

    platform.m_basePath = queryBasePath();
    logDebug("Base path: {}", toUtf8String(platform.m_basePath));
    platform.m_organization = desc.organization;
    platform.m_appName = desc.appName;
    return platform;
}

Platform::~Platform()
{
    if (m_initialized)
    {
        SDL_Quit();
    }
}

Platform::Platform(Platform&& other) noexcept
    : m_initialized(std::exchange(other.m_initialized, false)), m_basePath(std::move(other.m_basePath)),
      m_organization(std::move(other.m_organization)), m_appName(std::move(other.m_appName)),
      m_videoDriver(std::move(other.m_videoDriver))
{
}

Platform& Platform::operator=(Platform&& other) noexcept
{
    if (this != &other)
    {
        // Only one Platform is live at a time, so at most one of the two owns SDL.
        if (m_initialized)
        {
            SDL_Quit();
        }
        m_initialized = std::exchange(other.m_initialized, false);
        m_basePath = std::move(other.m_basePath);
        m_organization = std::move(other.m_organization);
        m_appName = std::move(other.m_appName);
        m_videoDriver = std::move(other.m_videoDriver);
    }
    return *this;
}

void Platform::pumpEvents(Window& window, Input& input)
{
    KAY_PROFILE_ZONE("Pump events");
    KAY_ASSERT(window.m_window != nullptr);
    input.beginFrame();

    // Window events are routed by id. Input events are not: the engine has one window and input state is
    // application-wide.
    SDL_Event event{};
    while (SDL_PollEvent(&event))
    {
        switch (event.type)
        {
            case SDL_EVENT_QUIT:
                window.requestClose();
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (event.window.windowID == window.m_id)
                {
                    window.requestClose();
                }
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                if (event.window.windowID == window.m_id)
                {
                    window.m_size = toExtent(event.window.data1, event.window.data2);
                }
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                if (event.window.windowID == window.m_id)
                {
                    // Only real changes count, so consumeResized() never forces a needless rebuild.
                    const Extent2D size = toExtent(event.window.data1, event.window.data2);
                    if (size != window.m_pixelSize)
                    {
                        window.m_pixelSize = size;
                        window.m_resized = true;
                    }
                }
                break;
            case SDL_EVENT_WINDOW_MINIMIZED:
                if (event.window.windowID == window.m_id)
                {
                    window.m_minimized = true;
                }
                break;
            case SDL_EVENT_WINDOW_RESTORED:
            case SDL_EVENT_WINDOW_MAXIMIZED:
                if (event.window.windowID == window.m_id)
                {
                    window.m_minimized = false;
                }
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                // Release events can go to another window while unfocused: drop all held state now.
                if (event.window.windowID == window.m_id)
                {
                    input.reset();
                }
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
            {
                // Repeats are a text-entry feature; gameplay input only tracks physical transitions.
                const auto scancode = static_cast<u32>(event.key.scancode);
                if (!event.key.repeat && scancode < kKeyCount)
                {
                    input.onKey(static_cast<Key>(scancode), event.key.down);
                }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (const std::optional<MouseButton> button = toMouseButton(event.button.button))
                {
                    input.onMouseButton(*button, event.button.down);
                }
                break;
            case SDL_EVENT_MOUSE_MOTION:
                input.onMouseMove(event.motion.x, event.motion.y, event.motion.xrel, event.motion.yrel);
                break;
            case SDL_EVENT_MOUSE_WHEEL:
            {
                // Undo the OS "natural scrolling" inversion: positive always means away from the user.
                const f32 sign = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                input.onMouseWheel(event.wheel.y * sign);
                break;
            }
            case SDL_EVENT_TEXT_INPUT:
                // Sent only while the window accepts text (Window::setTextInput). The text belongs to SDL's
                // event queue, so Input copies it.
                if (event.text.text != nullptr)
                {
                    input.onText(event.text.text);
                }
                break;
            default:
                break;
        }
    }
}

const std::filesystem::path& Platform::basePath() const
{
    return m_basePath;
}

std::optional<std::filesystem::path> Platform::userDataPath() const
{
    PlatformDesc desc;
    desc.organization = m_organization;
    desc.appName = m_appName;
    return userDataPath(desc);
}

std::optional<std::filesystem::path> Platform::userDataPath(const PlatformDesc& desc)
{
    // UTF-8 and owned by the caller, unlike SDL_GetBasePath's. SDL_GetPrefPath does not need SDL_Init.
    char* const utf8Path = SDL_GetPrefPath(desc.organization.c_str(), desc.appName.c_str());
    if (utf8Path == nullptr)
    {
        logError("Cannot create the user data folder for {}/{}: {}", desc.organization, desc.appName,
                 SDL_GetError());
        return std::nullopt;
    }
    std::filesystem::path path(std::u8string_view(reinterpret_cast<const char8_t*>(utf8Path)));
    SDL_free(utf8Path);
    return path;
}

std::string_view Platform::videoDriver() const
{
    return m_videoDriver;
}

} // namespace kay::platform
