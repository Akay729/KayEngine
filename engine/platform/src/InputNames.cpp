// SPDX-License-Identifier: MIT
// The names of keys and buttons, for the files that bind them and for the user.
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Gamepad.h"
#include "kay/platform/Input.h"

namespace kay::platform
{
namespace
{

template <typename Value>
struct Named
{
    Value value;
    std::string_view name;
};

constexpr std::string_view kUnknown = "Unknown";

// clang-format off
constexpr auto kKeys = std::to_array<Named<Key>>({
    {Key::A, "A"},
    {Key::B, "B"},
    {Key::C, "C"},
    {Key::D, "D"},
    {Key::E, "E"},
    {Key::F, "F"},
    {Key::G, "G"},
    {Key::H, "H"},
    {Key::I, "I"},
    {Key::J, "J"},
    {Key::K, "K"},
    {Key::L, "L"},
    {Key::M, "M"},
    {Key::N, "N"},
    {Key::O, "O"},
    {Key::P, "P"},
    {Key::Q, "Q"},
    {Key::R, "R"},
    {Key::S, "S"},
    {Key::T, "T"},
    {Key::U, "U"},
    {Key::V, "V"},
    {Key::W, "W"},
    {Key::X, "X"},
    {Key::Y, "Y"},
    {Key::Z, "Z"},
    {Key::Num1, "Num1"},
    {Key::Num2, "Num2"},
    {Key::Num3, "Num3"},
    {Key::Num4, "Num4"},
    {Key::Num5, "Num5"},
    {Key::Num6, "Num6"},
    {Key::Num7, "Num7"},
    {Key::Num8, "Num8"},
    {Key::Num9, "Num9"},
    {Key::Num0, "Num0"},
    {Key::Enter, "Enter"},
    {Key::Escape, "Escape"},
    {Key::Backspace, "Backspace"},
    {Key::Tab, "Tab"},
    {Key::Space, "Space"},
    {Key::Minus, "Minus"},
    {Key::Equals, "Equals"},
    {Key::LeftBracket, "LeftBracket"},
    {Key::RightBracket, "RightBracket"},
    {Key::Backslash, "Backslash"},
    {Key::NonUsHash, "NonUsHash"},
    {Key::Semicolon, "Semicolon"},
    {Key::Apostrophe, "Apostrophe"},
    {Key::Grave, "Grave"},
    {Key::Comma, "Comma"},
    {Key::Period, "Period"},
    {Key::Slash, "Slash"},
    {Key::CapsLock, "CapsLock"},
    {Key::F1, "F1"},
    {Key::F2, "F2"},
    {Key::F3, "F3"},
    {Key::F4, "F4"},
    {Key::F5, "F5"},
    {Key::F6, "F6"},
    {Key::F7, "F7"},
    {Key::F8, "F8"},
    {Key::F9, "F9"},
    {Key::F10, "F10"},
    {Key::F11, "F11"},
    {Key::F12, "F12"},
    {Key::PrintScreen, "PrintScreen"},
    {Key::ScrollLock, "ScrollLock"},
    {Key::Pause, "Pause"},
    {Key::Insert, "Insert"},
    {Key::Home, "Home"},
    {Key::PageUp, "PageUp"},
    {Key::Delete, "Delete"},
    {Key::End, "End"},
    {Key::PageDown, "PageDown"},
    {Key::Right, "Right"},
    {Key::Left, "Left"},
    {Key::Down, "Down"},
    {Key::Up, "Up"},
    {Key::NumLock, "NumLock"},
    {Key::KeypadDivide, "KeypadDivide"},
    {Key::KeypadMultiply, "KeypadMultiply"},
    {Key::KeypadMinus, "KeypadMinus"},
    {Key::KeypadPlus, "KeypadPlus"},
    {Key::KeypadEnter, "KeypadEnter"},
    {Key::Keypad1, "Keypad1"},
    {Key::Keypad2, "Keypad2"},
    {Key::Keypad3, "Keypad3"},
    {Key::Keypad4, "Keypad4"},
    {Key::Keypad5, "Keypad5"},
    {Key::Keypad6, "Keypad6"},
    {Key::Keypad7, "Keypad7"},
    {Key::Keypad8, "Keypad8"},
    {Key::Keypad9, "Keypad9"},
    {Key::Keypad0, "Keypad0"},
    {Key::KeypadPeriod, "KeypadPeriod"},
    {Key::NonUsBackslash, "NonUsBackslash"},
    {Key::Menu, "Menu"},
    {Key::LeftCtrl, "LeftCtrl"},
    {Key::LeftShift, "LeftShift"},
    {Key::LeftAlt, "LeftAlt"},
    {Key::LeftSuper, "LeftSuper"},
    {Key::RightCtrl, "RightCtrl"},
    {Key::RightShift, "RightShift"},
    {Key::RightAlt, "RightAlt"},
    {Key::RightSuper, "RightSuper"},
});
// clang-format on

constexpr auto kMouseButtons = std::to_array<Named<MouseButton>>({
    {MouseButton::Left, "Left"},
    {MouseButton::Middle, "Middle"},
    {MouseButton::Right, "Right"},
    {MouseButton::X1, "X1"},
    {MouseButton::X2, "X2"},
});
static_assert(kMouseButtons.size() == kMouseButtonCount);

constexpr auto kGamepadButtons = std::to_array<Named<GamepadButton>>({
    {GamepadButton::South, "South"},
    {GamepadButton::East, "East"},
    {GamepadButton::West, "West"},
    {GamepadButton::North, "North"},
    {GamepadButton::Back, "Back"},
    {GamepadButton::Guide, "Guide"},
    {GamepadButton::Start, "Start"},
    {GamepadButton::LeftStickPress, "LeftStickPress"},
    {GamepadButton::RightStickPress, "RightStickPress"},
    {GamepadButton::LeftShoulder, "LeftShoulder"},
    {GamepadButton::RightShoulder, "RightShoulder"},
    {GamepadButton::DpadUp, "DpadUp"},
    {GamepadButton::DpadDown, "DpadDown"},
    {GamepadButton::DpadLeft, "DpadLeft"},
    {GamepadButton::DpadRight, "DpadRight"},
});
static_assert(kGamepadButtons.size() == kGamepadButtonCount);

template <typename Value, usize Count>
[[nodiscard]] std::string_view nameOf(const std::array<Named<Value>, Count>& table, Value value)
{
    const auto found = std::ranges::find(table, value, &Named<Value>::value);
    return found != table.end() ? found->name : kUnknown;
}

[[nodiscard]] constexpr char lowerCase(char character)
{
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
}

template <typename Value, usize Count>
[[nodiscard]] std::optional<Value> valueOf(const std::array<Named<Value>, Count>& table,
                                           std::string_view name)
{
    const auto found =
        std::ranges::find_if(table, [name](const Named<Value>& entry)
                             { return std::ranges::equal(entry.name, name, {}, lowerCase, lowerCase); });
    return found != table.end() ? std::optional(found->value) : std::nullopt;
}

} // namespace

std::string_view toString(Key key)
{
    return nameOf(kKeys, key);
}

std::string_view toString(MouseButton button)
{
    return nameOf(kMouseButtons, button);
}

std::string_view toString(GamepadButton button)
{
    return nameOf(kGamepadButtons, button);
}

std::string_view toString(GamepadAxis axis)
{
    switch (axis)
    {
        case GamepadAxis::LeftX:
            return "LeftX";
        case GamepadAxis::LeftY:
            return "LeftY";
        case GamepadAxis::RightX:
            return "RightX";
        case GamepadAxis::RightY:
            return "RightY";
        case GamepadAxis::LeftTrigger:
            return "LeftTrigger";
        case GamepadAxis::RightTrigger:
            return "RightTrigger";
    }
    return kUnknown;
}

std::string_view toString(GamepadType type)
{
    switch (type)
    {
        case GamepadType::Other:
            return "other";
        case GamepadType::Xbox:
            return "Xbox";
        case GamepadType::PlayStation:
            return "PlayStation";
        case GamepadType::Nintendo:
            return "Nintendo";
    }
    return kUnknown;
}

std::optional<Key> keyFromName(std::string_view name)
{
    return valueOf(kKeys, name);
}

std::optional<MouseButton> mouseButtonFromName(std::string_view name)
{
    return valueOf(kMouseButtons, name);
}

std::optional<GamepadButton> gamepadButtonFromName(std::string_view name)
{
    return valueOf(kGamepadButtons, name);
}

} // namespace kay::platform
