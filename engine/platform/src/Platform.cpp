// SPDX-License-Identifier: MIT
#include "kay/platform/Platform.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_properties.h>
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

// The buttons and the axes of SDL come in the same order; the buttons after ours, those that few gamepads
// have, are not tracked.
static_assert(static_cast<u32>(SDL_GAMEPAD_BUTTON_SOUTH) == static_cast<u32>(GamepadButton::South));
static_assert(static_cast<u32>(SDL_GAMEPAD_BUTTON_NORTH) == static_cast<u32>(GamepadButton::North));
static_assert(static_cast<u32>(SDL_GAMEPAD_BUTTON_START) == static_cast<u32>(GamepadButton::Start));
static_assert(static_cast<u32>(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) ==
              static_cast<u32>(GamepadButton::RightShoulder));
static_assert(static_cast<u32>(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) == static_cast<u32>(GamepadButton::DpadRight));
static_assert(static_cast<u32>(SDL_GAMEPAD_AXIS_LEFTX) == static_cast<u32>(GamepadAxis::LeftX));
static_assert(static_cast<u32>(SDL_GAMEPAD_AXIS_RIGHTY) == static_cast<u32>(GamepadAxis::RightY));
static_assert(static_cast<u32>(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) ==
              static_cast<u32>(GamepadAxis::RightTrigger));
static_assert(static_cast<u32>(SDL_GAMEPAD_AXIS_COUNT) == kGamepadAxisCount);

[[nodiscard]] GamepadType toGamepadType(SDL_GamepadType type)
{
    switch (type)
    {
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return GamepadType::Xbox;
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5:
            return GamepadType::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return GamepadType::Nintendo;
        default:
            return GamepadType::Other;
    }
}

// From -32768 to 32767, or from 0 for a trigger.
[[nodiscard]] f32 toAxisValue(Sint16 value)
{
    return std::max(static_cast<f32>(value) / static_cast<f32>(SDL_JOYSTICK_AXIS_MAX), -1.0f);
}

[[nodiscard]] Uint16 toMotorStrength(f32 strength)
{
    return static_cast<Uint16>(std::lround(std::clamp(strength, 0.0f, 1.0f) * 65535.0f));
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

    if (!SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, desc.endsThroughEvents ? "0" : "1"))
    {
        logDebug("SDL decides about the signals by itself: {}", SDL_GetError()); // as above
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

    // Apart from the video, without which there is no program: a game without gamepads still has a keyboard.
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
    {
        logWarn("Gamepads cannot be used: {}", SDL_GetError());
    }

    platform.m_basePath = queryBasePath();
    logDebug("Base path: {}", toUtf8String(platform.m_basePath));
    platform.m_organization = desc.organization;
    platform.m_appName = desc.appName;
    return platform;
}

Platform::~Platform()
{
    shutDown();
}

void Platform::shutDown()
{
    for (SDL_Gamepad* const gamepad : m_gamepads)
    {
        SDL_CloseGamepad(gamepad);
    }
    m_gamepads.clear();
    if (std::exchange(m_initialized, false))
    {
        SDL_Quit();
    }
}

Platform::Platform(Platform&& other) noexcept
    : m_initialized(std::exchange(other.m_initialized, false)),
      m_gamepads(std::exchange(other.m_gamepads, {})), m_basePath(std::move(other.m_basePath)),
      m_organization(std::move(other.m_organization)), m_appName(std::move(other.m_appName)),
      m_videoDriver(std::move(other.m_videoDriver))
{
}

Platform& Platform::operator=(Platform&& other) noexcept
{
    if (this != &other)
    {
        // Only one Platform is live at a time, so at most one of the two owns SDL.
        shutDown();
        m_initialized = std::exchange(other.m_initialized, false);
        m_gamepads = std::exchange(other.m_gamepads, {});
        m_basePath = std::move(other.m_basePath);
        m_organization = std::move(other.m_organization);
        m_appName = std::move(other.m_appName);
        m_videoDriver = std::move(other.m_videoDriver);
    }
    return *this;
}

void Platform::openGamepad(GamepadId id, Input& input)
{
    if (SDL_GetGamepadFromID(id) != nullptr)
    {
        return;
    }
    SDL_Gamepad* const gamepad = SDL_OpenGamepad(id);
    if (gamepad == nullptr)
    {
        logWarn("Cannot open the gamepad {}: {}", id, SDL_GetError());
        return;
    }
    m_gamepads.push_back(gamepad);
    GamepadInfo info;
    info.id = id;
    const char* const name = SDL_GetGamepadName(gamepad);
    info.name = name != nullptr ? name : "Gamepad";
    info.type = toGamepadType(SDL_GetGamepadType(gamepad));
    info.canRumble =
        SDL_GetBooleanProperty(SDL_GetGamepadProperties(gamepad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
    logInfo("Gamepad connected: {} (type {}, {})", info.name, toString(info.type),
            info.canRumble ? "rumbles" : "does not rumble");
    input.onGamepadConnected(info);
}

void Platform::closeGamepad(GamepadId id, Input& input)
{
    SDL_Gamepad* const gamepad = SDL_GetGamepadFromID(id);
    const auto found = std::ranges::find(m_gamepads, gamepad);
    if (gamepad == nullptr || found == m_gamepads.end())
    {
        return;
    }
    const char* const name = SDL_GetGamepadName(gamepad);
    logInfo("Gamepad disconnected: {}", name != nullptr ? name : "Gamepad");
    input.onGamepadDisconnected(id);
    m_gamepads.erase(found);
    SDL_CloseGamepad(gamepad);
}

bool Platform::rumble(GamepadId gamepad, f32 low, f32 high, f32 seconds)
{
    SDL_Gamepad* const open = SDL_GetGamepadFromID(gamepad);
    return open != nullptr && SDL_RumbleGamepad(open, toMotorStrength(low), toMotorStrength(high),
                                                static_cast<Uint32>(std::max(seconds, 0.0f) * 1000.0f));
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
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                // The reset has put the sticks at 0, and one that has not moved since sends no event.
                if (event.window.windowID == window.m_id)
                {
                    for (SDL_Gamepad* const gamepad : m_gamepads)
                    {
                        for (u32 axis = 0; axis < kGamepadAxisCount; ++axis)
                        {
                            input.onGamepadAxis(
                                SDL_GetGamepadID(gamepad), static_cast<GamepadAxis>(axis),
                                toAxisValue(SDL_GetGamepadAxis(gamepad, static_cast<SDL_GamepadAxis>(axis))));
                        }
                    }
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
            case SDL_EVENT_GAMEPAD_ADDED:
                openGamepad(event.gdevice.which, input);
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                closeGamepad(event.gdevice.which, input);
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                input.onGamepadButton(event.gbutton.which, static_cast<GamepadButton>(event.gbutton.button),
                                      event.gbutton.down);
                break;
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                input.onGamepadAxis(event.gaxis.which, static_cast<GamepadAxis>(event.gaxis.axis),
                                    toAxisValue(event.gaxis.value));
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
