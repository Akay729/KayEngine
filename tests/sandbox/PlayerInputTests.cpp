// SPDX-License-Identifier: MIT
// The input of the sandbox (sandbox/src/PlayerInput.h, compiled into the tests): from the keys to the camera,
// with what the user has changed, and the section "Input" of the panel, drawn in frames of ImGui that nothing
// displays.
#include <filesystem>
#include <optional>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_joystick.h>
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "PlayerInput.h"
#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/game/FixedStepClock.h"
#include "kay/io/FileSystem.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"

using kay::game::InputAccess;
using kay::game::kStepNanoseconds;
using kay::platform::Key;
using kay::sandbox::PlayerInput;

namespace
{

void mountAll(kay::io::FileSystem& files, const kay::tests::ScratchDirectory& scratch)
{
    REQUIRE(files.mount("content", std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content"));
    REQUIRE(files.mount("user", scratch.path(), kay::io::MountAccess::ReadWrite));
}

} // namespace

TEST_CASE("sandbox::PlayerInput: the keys move the camera, unless they are ImGui's, and as the user wants")
{
    const kay::tests::ScratchDirectory scratch("player-input");
    kay::io::FileSystem files;
    mountAll(files, scratch);
    {
        PlayerInput player(files, true);
        kay::CVarRegistry console;
        player.registerCVars(console);
        REQUIRE(player.load());
        kay::platform::Input input;
        input.onKey(Key::W, true);
        input.onMouseButton(kay::platform::MouseButton::Right, true);
        input.onMouseMove(100.0f, 100.0f, 10.0f, 0.0f);
        player.update(input, kStepNanoseconds, {});
        CHECK(player.camera().move.z == 1.0f);
        CHECK(player.camera().yawDelta < 0.0f);
        CHECK(player.holdsMouse());

        InputAccess none;
        none.keyboard = false;
        none.mouse = false;
        player.update(input, kStepNanoseconds, none);
        CHECK(player.camera().move.z == 0.0f);
        CHECK(player.camera().yawDelta == 0.0f);
        CHECK_FALSE(player.holdsMouse());

        CHECK(console.execute("input.bind camera.Move Left,Right,Down,Up").succeeded);
        CHECK(console.setFromText("input.mouseSensitivity", "2").succeeded);
        player.update(input, kStepNanoseconds, {});
        CHECK(player.camera().move.z == 0.0f);
        CHECK(player.camera().yawDelta == doctest::Approx(-0.05f));
    }
    // The next run finds the keys again, one that does not remember does not.
    for (const bool remembers : {true, false})
    {
        CAPTURE(remembers);
        PlayerInput player(files, remembers);
        REQUIRE(player.load());
        kay::platform::Input input;
        input.onKey(Key::Up, true);
        player.update(input, kStepNanoseconds, {});
        CHECK(player.camera().move.z == (remembers ? 1.0f : 0.0f));
    }
}

TEST_CASE("sandbox::PlayerInput: the actions of the scene of the physics, only where they are turned on")
{
    const kay::tests::ScratchDirectory scratch("player-input-playground");
    kay::io::FileSystem files;
    mountAll(files, scratch);
    PlayerInput player(files, false);
    REQUIRE(player.load());
    kay::platform::Input input;
    const auto press = [&](Key key, InputAccess access)
    {
        input.beginFrame();
        input.onKey(key, true);
        player.update(input, kStepNanoseconds, access);
        input.beginFrame();
        input.onKey(key, false);
    };
    press(Key::F, {});
    CHECK_FALSE(player.throwsBall());
    player.update(input, kStepNanoseconds, {});
    player.enablePlayground(true);
    player.update(input, kStepNanoseconds, {});
    press(Key::F, {});
    CHECK(player.throwsBall());
    CHECK_FALSE(player.resetsPlayground());
    player.update(input, kStepNanoseconds, {});
    CHECK_FALSE(player.throwsBall());
    press(Key::R, {});
    CHECK(player.resetsPlayground());
    player.update(input, kStepNanoseconds, {});

    // The left button is ImGui's over its windows.
    InputAccess access;
    access.mouse = false;
    input.beginFrame();
    input.onMouseButton(kay::platform::MouseButton::Left, true);
    player.update(input, kStepNanoseconds, access);
    CHECK_FALSE(player.throwsBall());
    input.beginFrame();
    input.onMouseButton(kay::platform::MouseButton::Left, false);
    player.update(input, kStepNanoseconds, {});
    input.beginFrame();
    input.onMouseButton(kay::platform::MouseButton::Left, true);
    player.update(input, kStepNanoseconds, {});
    CHECK(player.throwsBall());
}

TEST_CASE("sandbox::PlayerInput: the section of the panel")
{
    const kay::tests::ScratchDirectory scratch("player-input-panel");
    kay::io::FileSystem files;
    mountAll(files, scratch);
    PlayerInput player(files, true);
    kay::CVarRegistry console;
    player.registerCVars(console);
    REQUIRE(player.load());
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen";
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());
    kay::platform::Input input;

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 1024.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    const auto frame = [&]
    {
        player.update(input, kStepNanoseconds, {});
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(ImVec2(600.0f, 900.0f));
        if (ImGui::Begin("Panel"))
        {
            ImGui::SetNextItemOpen(true);
            player.drawPanelSection(input, *platform);
        }
        ImGui::End();
        ImGui::EndFrame();
    };
    const auto press = [&](const char* item)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName("Panel")->GetID(item));
        frame();
        frame();
    };
    frame(); // without a gamepad
    kay::platform::GamepadInfo gamepad;
    gamepad.id = 1;
    gamepad.name = "A gamepad";
    gamepad.canRumble = true;
    input.onGamepadConnected(gamepad);
    input.onKey(Key::W, true);
    frame();
    frame();
    // Drawing it changes nothing.
    CHECK(console.find("input.stickDeadZone")->value() ==
          console.find("input.stickDeadZone")->defaultValue());
    CHECK(files.listDirectory("user:/")->empty());

    press("Invert the mouse");
    CHECK((console.find("input.invertMouseY")->value() == kay::CVarValue(true)));
    CHECK((console.find("input.invertStickY")->value() == kay::CVarValue(false)));
    press("Rumble"); // of a gamepad that SDL does not know: nothing happens

    CHECK(console.execute("input.bind camera.Fast Space").succeeded);
    CHECK(console.execute("input.list camera").text.find("(changed)") != std::string::npos);
    frame();
    press("Default bindings");
    CHECK(console.execute("input.list camera").text.find("(changed)") == std::string::npos);
    ImGui::DestroyContext();
}

TEST_CASE("sandbox::PlayerInput: a gamepad flies the camera, from SDL to the last function")
{
    const kay::tests::ScratchDirectory scratch("player-input-gamepad");
    kay::io::FileSystem files;
    mountAll(files, scratch);
    PlayerInput player(files, false);
    REQUIRE(player.load());
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen";
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());
    // The window of the test does not have the keyboard.
    REQUIRE(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"));
    std::optional<kay::platform::Window> window =
        kay::platform::Window::create(*platform, kay::platform::WindowDesc{});
    REQUIRE(window.has_value());

    SDL_VirtualJoystickDesc gamepad;
    SDL_INIT_INTERFACE(&gamepad);
    gamepad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    gamepad.naxes = SDL_GAMEPAD_AXIS_COUNT;
    gamepad.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    gamepad.name = "kay-tests gamepad";
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&gamepad);
    REQUIRE(id != 0);
    kay::platform::Input input;
    const auto frame = [&]
    {
        platform->pumpEvents(*window, input);
        player.update(input, kStepNanoseconds, {});
        return player.camera();
    };
    CHECK((frame().move == kay::math::Vec3(0.0f)));
    SDL_Joystick* const joystick = SDL_GetJoystickFromID(id);
    REQUIRE(joystick != nullptr);
    // Forward, up, and the view up and to the right.
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, SDL_JOYSTICK_AXIS_MAX));
    CHECK(SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, SDL_JOYSTICK_AXIS_MIN));
    CHECK(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_STICK, true));
    SDL_UpdateJoysticks();
    const kay::game::FlyCameraInput flown = frame();
    CHECK(flown.move.x == doctest::Approx(0.0f));
    CHECK(flown.move.y == doctest::Approx(1.0f));
    CHECK(flown.move.z == doctest::Approx(1.0f));
    CHECK(flown.speed == kay::game::kFastFlySpeed);
    CHECK(flown.yawDelta < 0.0f);
    CHECK(flown.pitchDelta > 0.0f);
    CHECK_FALSE(player.holdsMouse());

    // Unplugged with the stick all the way: the camera stops.
    CHECK(SDL_DetachVirtualJoystick(id));
    CHECK((frame().move == kay::math::Vec3(0.0f)));
    CHECK(frame().yawDelta == 0.0f);
    window.reset();
    SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}
