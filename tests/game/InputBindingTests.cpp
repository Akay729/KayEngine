// SPDX-License-Identifier: MIT
// The texts of the bindings, as the file and the console have them.
#include <initializer_list>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "kay/game/InputBinding.h"

using kay::game::ActionType;
using kay::game::InputBinding;
using kay::game::InputSource;
using kay::game::parseInputBinding;

TEST_CASE("game::parseInputBinding: what each type of action takes, and back to the same text")
{
    struct Good
    {
        std::string_view text;
        ActionType type;
        kay::u32 sources;
    };
    for (const Good& good : {
             Good{"Space", ActionType::Button, 1},
             Good{"Num1", ActionType::Button, 1},
             Good{"Mouse.Left", ActionType::Button, 1},
             Good{"Mouse.WheelUp", ActionType::Button, 1},
             Good{"Gamepad.South", ActionType::Button, 1},
             Good{"Gamepad.RightTrigger", ActionType::Button, 1},
             Good{"LeftCtrl+S", ActionType::Button, 1},
             Good{"Gamepad.LeftShoulder+Mouse.WheelDown", ActionType::Button, 1},
             Good{"Q,E", ActionType::Axis1D, 2},
             Good{"Gamepad.LeftTrigger,Gamepad.RightTrigger", ActionType::Axis1D, 2},
             Good{"A,D,S,W", ActionType::Axis2D, 4},
             Good{"Gamepad.LeftStick", ActionType::Axis2D, 1},
             Good{"Gamepad.DpadLeft,Gamepad.DpadRight,Gamepad.DpadDown,Gamepad.DpadUp", ActionType::Look, 4},
             Good{"Gamepad.RightStick", ActionType::Look, 1},
             Good{"Mouse.Motion", ActionType::Look, 1},
             Good{"Mouse.Right+Mouse.Motion", ActionType::Look, 1},
         })
    {
        CAPTURE(good.text);
        std::string error;
        const std::optional<InputBinding> binding = parseInputBinding(good.text, good.type, error);
        REQUIRE(binding.has_value());
        CHECK(binding->sourceCount == good.sources);
        CHECK(binding->modifier.has_value() == (good.text.find('+') != std::string_view::npos));
        CHECK(kay::game::toString(*binding) == good.text);
        CHECK(error.empty());
    }

    std::string error;
    const auto chord = parseInputBinding("mouse.right+MOUSE.motion", ActionType::Look, error);
    REQUIRE(chord.has_value());
    CHECK(kay::game::toString(*chord) == "Mouse.Right+Mouse.Motion");
    CHECK((chord->sources[0].kind == InputSource::Kind::MouseMotion));
    CHECK((chord->modifier == InputSource{InputSource::Kind::MouseButton,
                                          static_cast<kay::u16>(kay::platform::MouseButton::Right)}));
}

TEST_CASE("game::parseInputBinding: what is wrong, said to whoever wrote it")
{
    struct Bad
    {
        std::string_view text;
        ActionType type;
        std::string_view error; // part of it
    };
    for (const Bad& bad : {
             Bad{"", ActionType::Button, "missing"},
             Bad{"Spcae", ActionType::Button, "'Spcae' is not a key"},
             Bad{"Mouse.Up", ActionType::Button, "'Mouse.Up' is not a key"},
             Bad{"Gamepad.A", ActionType::Button, "'Gamepad.A' is not a key"},
             Bad{"Unknown", ActionType::Button, "is not a key"},
             Bad{"A, D", ActionType::Axis1D, "' D' is not a key"},
             Bad{"A,", ActionType::Axis1D, "missing"},
             Bad{"+A", ActionType::Button, "missing"},
             Bad{"LeftCtrl+", ActionType::Button, "missing"},
             Bad{"LeftCtrl+LeftShift+S", ActionType::Button, "is not a key"}, // one modifier
             Bad{"Mouse.Motion+S", ActionType::Button, "cannot be held"},
             Bad{"Mouse.WheelUp+S", ActionType::Button, "cannot be held"},
             Bad{"A,D,S,W,E", ActionType::Axis2D, "more than four"},
             Bad{"A,D", ActionType::Button, "a key or a button, such as"},
             Bad{"Mouse.Motion", ActionType::Button, "a key or a button, such as"},
             Bad{"Space", ActionType::Axis1D, "two keys"},
             Bad{"Mouse.WheelDown,Mouse.WheelUp", ActionType::Axis1D, "two keys"},
             Bad{"A,D", ActionType::Axis2D, "a stick, or four keys"},
             Bad{"Mouse.Motion", ActionType::Axis2D, "a stick, or four keys"},
             Bad{"A,D,Gamepad.LeftStick", ActionType::Look, "Mouse.Motion, a stick"},
         })
    {
        CAPTURE(bad.text);
        std::string error;
        CHECK_FALSE(parseInputBinding(bad.text, bad.type, error).has_value());
        CAPTURE(error);
        CHECK(error.find(bad.error) != std::string::npos);
    }
}
