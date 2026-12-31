// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay::platform
{

// The buttons of a gamepad, named after where they are: the four on the right side are South, East, West and
// North, which are A, B, X and Y on an Xbox gamepad and cross, circle, square and triangle on a PlayStation
// one. SDL knows where they are on each model.
enum class GamepadButton : u8
{
    South,
    East,
    West,
    North,
    Back,
    Guide, // the system often keeps it for itself
    Start,
    LeftStickPress,
    RightStickPress,
    LeftShoulder,
    RightShoulder,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
};
inline constexpr u32 kGamepadButtonCount = 15;

enum class GamepadAxis : u8
{
    LeftX, // the sticks: from -1, left or up, to 1, right or down; about 0 when nobody touches them
    LeftY,
    RightX,
    RightY,
    LeftTrigger, // the triggers: from 0 to 1, pressed all the way
    RightTrigger,
};
inline constexpr u32 kGamepadAxisCount = 6;

// The families of gamepads, whose buttons have different names and symbols.
enum class GamepadType : u8
{
    Other,
    Xbox,
    PlayStation,
    Nintendo,
};

// "South", "LeftStickPress", ...; "LeftTrigger", ...; "Xbox", ...
[[nodiscard]] std::string_view toString(GamepadButton button);
[[nodiscard]] std::string_view toString(GamepadAxis axis);
[[nodiscard]] std::string_view toString(GamepadType type);
// The button with this name, in upper or lower case.
[[nodiscard]] std::optional<GamepadButton> gamepadButtonFromName(std::string_view name);

// A gamepad while it is connected: one that comes back gets another. 0 is no gamepad.
using GamepadId = u32;
inline constexpr GamepadId kNoGamepad = 0;

struct GamepadInfo
{
    GamepadId id = kNoGamepad;
    std::string name; // "Xbox Wireless Controller"
    GamepadType type = GamepadType::Other;
    bool canRumble = false;
};

} // namespace kay::platform
