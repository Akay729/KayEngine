// SPDX-License-Identifier: MIT
// The gamepads through SDL, from the event to platform::Input, with a virtual joystick of SDL in place of a
// real one.
#include <optional>
#include <utility>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_joystick.h>
#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Gamepad.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"

namespace
{

using kay::platform::GamepadAxis;
using kay::platform::GamepadButton;
using kay::platform::GamepadInfo;
using kay::platform::GamepadType;
using kay::platform::Input;
using kay::platform::Platform;
using kay::platform::Window;

struct Motors
{
    Uint16 low = 0;
    Uint16 high = 0;
    int calls = 0;
};

bool SDLCALL onRumble(void* userdata, Uint16 low, Uint16 high)
{
    auto& motors = *static_cast<Motors*>(userdata);
    motors.low = low;
    motors.high = high;
    ++motors.calls;
    return true;
}

// Those of an Xbox 360 gamepad, as SDL describes it to who opens it.
[[nodiscard]] SDL_JoystickID attachGamepad(const char* name, Motors* motors)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = 0x045e;
    desc.product_id = 0x028e;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = name;
    if (motors != nullptr)
    {
        desc.userdata = motors;
        desc.Rumble = onRumble;
    }
    return SDL_AttachVirtualJoystick(&desc);
}

} // namespace

TEST_CASE("platform::Platform: a gamepad from when it is connected to when it goes away")
{
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen";
    std::optional<Platform> platform = Platform::create(desc);
    REQUIRE(platform.has_value());
    // Nobody gives the keyboard to the window of a test, and without it SDL keeps the gamepads still.
    REQUIRE(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"));
    std::optional<Window> window = Window::create(*platform, kay::platform::WindowDesc{});
    REQUIRE(window.has_value());
    Input input;
    platform->pumpEvents(*window, input);
    const kay::u32 others = input.gamepadCount(); // those of who runs the tests

    Motors motors;
    const SDL_JoystickID id = attachGamepad("Virtual pad", &motors);
    REQUIRE(id != 0);
    platform->pumpEvents(*window, input);
    REQUIRE(input.gamepadCount() == others + 1);
    SDL_Joystick* const joystick = SDL_GetJoystickFromID(id); // the platform has opened it
    REQUIRE(joystick != nullptr);

    CHECK(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MIN));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, 16384));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX));
    platform->pumpEvents(*window, input);
    CHECK(input.wasGamepadButtonPressed(GamepadButton::South));
    CHECK(input.isGamepadButtonDown(GamepadButton::DpadLeft));
    CHECK_FALSE(input.isGamepadButtonDown(GamepadButton::East));
    CHECK(input.gamepadAxis(GamepadAxis::LeftX) == -1.0f);
    CHECK(input.gamepadAxis(GamepadAxis::RightY) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(input.gamepadAxis(GamepadAxis::RightTrigger) == doctest::Approx(1.0f));
    REQUIRE(input.activeGamepad() != nullptr);
    const GamepadInfo info = *input.activeGamepad();
    CHECK(info.id == id);
    CHECK((info.type == GamepadType::Xbox));
    CHECK_FALSE(info.name.empty());
    CHECK(info.canRumble);

    CHECK(platform->rumble(id, 1.0f, 0.5f, 10.0f));
    CHECK(motors.low == 65535);
    CHECK(motors.high == 32768);
    CHECK(platform->rumble(id, 0.0f, 0.0f, 0.0f));
    CHECK(motors.low == 0);
    CHECK_FALSE(platform->rumble(kay::platform::kNoGamepad, 1.0f, 1.0f, 1.0f));

    CHECK(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false));
    platform->pumpEvents(*window, input);
    CHECK(input.wasGamepadButtonReleased(GamepadButton::South));

    // Unplugged with a button held.
    CHECK(SDL_DetachVirtualJoystick(id));
    platform->pumpEvents(*window, input);
    CHECK(input.gamepadCount() == others);
    CHECK(input.wasGamepadButtonReleased(GamepadButton::DpadLeft));
    CHECK_FALSE(input.isGamepadButtonDown(GamepadButton::DpadLeft));
    CHECK_FALSE(platform->rumble(id, 1.0f, 1.0f, 1.0f));

    // One that is still connected when the platform goes away is closed with it.
    REQUIRE(attachGamepad("Left behind", nullptr) != 0);
    platform->pumpEvents(*window, input);
    CHECK(input.gamepadCount() == others + 1);
    Platform moved = std::move(*platform);
    moved.pumpEvents(*window, input);
    window.reset();
    SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}
