// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Gamepad.h"
#include "kay/platform/Input.h"

namespace kay::game
{

// What the player can do with an action (ActionMap).
enum class ActionType : u8
{
    Button, // to jump, to open a door: it is pressed, held, released
    Axis1D, // from -1 to 1: to rise and to go down
    Axis2D, // within a circle of radius 1: to walk
    Look,   // to turn the view: how far, in radians, since the frame before
};

[[nodiscard]] std::string_view toString(ActionType type);

// One thing under the hands of the player.
struct InputSource
{
    enum class Kind : u8
    {
        Key,           // `code` is a platform::Key
        MouseButton,   // a platform::MouseButton
        WheelUp,       // a notch of the wheel, away from the player
        WheelDown,     // towards the player
        MouseMotion,   // both directions
        GamepadButton, // a platform::GamepadButton
        LeftTrigger,
        RightTrigger,
        LeftStick, // both directions
        RightStick,
    };

    Kind kind = Kind::Key;
    u16 code = 0;

    bool operator==(const InputSource&) const = default;
};

// What moves an action. As a text, in the file of the bindings and in the console:
//
//     Space  Mouse.Left  Mouse.WheelUp  Gamepad.South  Gamepad.RightTrigger
//                                             one key or button, for a Button
//     Q,E    Gamepad.LeftTrigger,Gamepad.RightTrigger
//                                             the negative one and the positive one, for an Axis1D
//     A,D,S,W    Gamepad.LeftStick            left, right, down and up, or a stick, for an Axis2D or a Look
//     Mouse.Motion                            for a Look
//     LeftCtrl+S    Mouse.Right+Mouse.Motion  only while the first is held, for any of them
//
// The keys are named after where they are on a US keyboard (platform::Key), the buttons of a gamepad after
// where they are too (platform::GamepadButton). Upper and lower case are the same.
struct InputBinding
{
    std::array<InputSource, 4> sources; // the first `sourceCount`: 1, 2 or 4
    u8 sourceCount = 0;
    std::optional<InputSource> modifier; // a key or a button

    bool operator==(const InputBinding&) const = default;
};

[[nodiscard]] std::string toString(const InputSource& source);
[[nodiscard]] std::string toString(const InputBinding& binding);

// The binding that `text` describes. nullopt when it does not describe one, or not one for an action of
// `type`; `error` then says why, for whoever wrote it.
[[nodiscard]] std::optional<InputBinding> parseInputBinding(std::string_view text, ActionType type,
                                                            std::string& error);

// Whether an action of `type` can have `binding`, as parseInputBinding checks.
[[nodiscard]] bool fits(const InputBinding& binding, ActionType type);

} // namespace kay::game
