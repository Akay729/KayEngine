// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <bitset>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/platform/Gamepad.h"

namespace kay::platform
{

inline constexpr u32 kKeyCount = 512; // == SDL_SCANCODE_COUNT (checked in Platform.cpp)
inline constexpr u32 kMouseButtonCount = 5;

// Physical key positions, named after the US layout and independent of the active keyboard layout.
// Values are USB HID keyboard usage IDs (identical to SDL scancodes), so no translation table is needed.
// clang-format off
enum class Key : u16
{
    Unknown = 0,
    A = 4, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z, // 4..29
    Num1 = 30, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9, Num0,                  // 30..39
    Enter = 40, Escape = 41, Backspace = 42, Tab = 43, Space = 44,
    Minus = 45, Equals = 46, LeftBracket = 47, RightBracket = 48, Backslash = 49,
    NonUsHash = 50, // on ISO keyboards, the key left of Enter (where the US layout has Backslash)
    Semicolon = 51, Apostrophe = 52, Grave = 53, Comma = 54, Period = 55, Slash = 56, CapsLock = 57,
    F1 = 58, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,                            // 58..69
    PrintScreen = 70, ScrollLock = 71, Pause = 72, Insert = 73, Home = 74, PageUp = 75,
    Delete = 76, End = 77, PageDown = 78, Right = 79, Left = 80, Down = 81, Up = 82,
    NumLock = 83, KeypadDivide = 84, KeypadMultiply = 85, KeypadMinus = 86, KeypadPlus = 87,
    KeypadEnter = 88, Keypad1 = 89, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6, Keypad7, Keypad8,
    Keypad9, Keypad0 = 98, KeypadPeriod = 99,                                          // 89..99
    NonUsBackslash = 100, // on ISO keyboards, the key left of Z (< and > on the Italian layout)
    Menu = 101,           // the context menu key (SDL's "application" key)
    LeftCtrl = 224, LeftShift = 225, LeftAlt = 226, LeftSuper = 227,
    RightCtrl = 228, RightShift = 229, RightAlt = 230, RightSuper = 231,
};
// clang-format on

enum class MouseButton : u8
{
    Left,
    Middle,
    Right,
    X1,
    X2,
};

// The names of the enumerators above, for files and for the user: "W", "Num1", "LeftCtrl"; "Left", "X1".
// "Unknown" for a value that has none.
[[nodiscard]] std::string_view toString(Key key);
[[nodiscard]] std::string_view toString(MouseButton button);
// The key or the button with this name, in upper or lower case.
[[nodiscard]] std::optional<Key> keyFromName(std::string_view name);
[[nodiscard]] std::optional<MouseButton> mouseButtonFromName(std::string_view name);

// The state of keyboard, mouse and gamepads in one frame. Pure logic: Platform::pumpEvents feeds it from SDL
// events and tests feed it directly. "Down" is a level that persists across frames; "pressed" and "released"
// are edges that last one frame.
//
// The gamepads are one for the game, which has one player: a button is down when it is on any of them, and an
// axis is that of the one that has moved it farthest.
class Input
{
public:
    // Clears the per-frame edges and deltas; Platform::pumpEvents calls it before draining the event queue.
    void beginFrame();
    // Releases every held key and button (e.g. focus lost) and reports them as released this frame; sticks
    // and triggers go back to 0.
    void reset();
    // Records a physical key transition; ignores Unknown and values >= kKeyCount. Callers filter key repeats.
    void onKey(Key key, bool down);
    // Records a mouse button transition.
    void onMouseButton(MouseButton button, bool down);
    // Records the cursor position in window coordinates; the deltas accumulate within a frame.
    void onMouseMove(f32 x, f32 y, f32 deltaX, f32 deltaY);
    // Records vertical wheel motion (positive = away from the user); accumulates within a frame.
    void onMouseWheel(f32 deltaY);
    // Records text typed by the user, UTF-8; accumulates within a frame. Text arrives only while the window
    // accepts it (Window::setTextInput).
    void onText(std::string_view utf8);

    // A gamepad has been connected: its buttons are up and its axes at 0.
    void onGamepadConnected(const GamepadInfo& info);
    // Its buttons that were held are released this frame.
    void onGamepadDisconnected(GamepadId id);
    // Those of a gamepad that is not connected are ignored. The axis values are kept within their range.
    void onGamepadButton(GamepadId id, GamepadButton button, bool down);
    void onGamepadAxis(GamepadId id, GamepadAxis axis, f32 value);

    // True while the key is held.
    [[nodiscard]] bool isKeyDown(Key key) const;
    // True if the key went down this frame (even if it was released again in the same frame).
    [[nodiscard]] bool wasKeyPressed(Key key) const;
    // True if the key went up this frame.
    [[nodiscard]] bool wasKeyReleased(Key key) const;
    // True while the button is held.
    [[nodiscard]] bool isMouseButtonDown(MouseButton button) const;
    // True if the button went down this frame.
    [[nodiscard]] bool wasMouseButtonPressed(MouseButton button) const;
    // True if the button went up this frame.
    [[nodiscard]] bool wasMouseButtonReleased(MouseButton button) const;
    // Last known cursor position, in window coordinates.
    [[nodiscard]] f32 mouseX() const;
    [[nodiscard]] f32 mouseY() const;
    // Cursor motion accumulated this frame (also reported in relative mouse mode).
    [[nodiscard]] f32 mouseDeltaX() const;
    [[nodiscard]] f32 mouseDeltaY() const;
    // Vertical wheel motion accumulated this frame.
    [[nodiscard]] f32 wheelDelta() const;
    // Text typed this frame, UTF-8, in order: the characters the keyboard layout and the input method
    // produced, repeats of a held key included. Empty while the window does not accept text.
    [[nodiscard]] std::string_view text() const;

    // As for the keys, on any gamepad.
    [[nodiscard]] bool isGamepadButtonDown(GamepadButton button) const;
    [[nodiscard]] bool wasGamepadButtonPressed(GamepadButton button) const;
    [[nodiscard]] bool wasGamepadButtonReleased(GamepadButton button) const;
    // As the hardware gives it: a stick that nobody touches is seldom at 0 exactly, and wants a dead zone.
    [[nodiscard]] f32 gamepadAxis(GamepadAxis axis) const;
    // The gamepad used last, for its name and to make it rumble; the first one connected until one is used,
    // nullptr without any. Valid until a gamepad comes or goes.
    [[nodiscard]] const GamepadInfo* activeGamepad() const;
    [[nodiscard]] u32 gamepadCount() const { return static_cast<u32>(m_gamepads.size()); }

private:
    struct Gamepad
    {
        GamepadInfo info;
        std::bitset<kGamepadButtonCount> down;
        std::array<f32, kGamepadAxisCount> axes{};
    };

    [[nodiscard]] Gamepad* findGamepad(GamepadId id);

    std::bitset<kKeyCount> m_keysDown;
    std::bitset<kKeyCount> m_keysPressed;
    std::bitset<kKeyCount> m_keysReleased;
    std::bitset<kMouseButtonCount> m_buttonsDown;
    std::bitset<kMouseButtonCount> m_buttonsPressed;
    std::bitset<kMouseButtonCount> m_buttonsReleased;
    f32 m_mouseX = 0.0f;
    f32 m_mouseY = 0.0f;
    f32 m_mouseDeltaX = 0.0f;
    f32 m_mouseDeltaY = 0.0f;
    f32 m_wheelDelta = 0.0f;
    std::string m_text;              // cleared every frame, keeping its memory
    std::vector<Gamepad> m_gamepads; // in the order in which they were connected
    GamepadId m_activeGamepad = kNoGamepad;
    std::bitset<kGamepadButtonCount> m_gamepadPressed;
    std::bitset<kGamepadButtonCount> m_gamepadReleased;
};

} // namespace kay::platform
