// SPDX-License-Identifier: MIT
// Tests for kay::platform::Input, the SDL-free input state that Platform::pumpEvents feeds every frame.
#include <string>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Gamepad.h"
#include "kay/platform/Input.h"

using kay::platform::GamepadAxis;
using kay::platform::GamepadButton;
using kay::platform::GamepadInfo;
using kay::platform::GamepadType;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::MouseButton;

TEST_CASE("Input: key press and release")
{
    Input input;
    CHECK_FALSE(input.isKeyDown(Key::W));

    input.onKey(Key::W, true);
    CHECK(input.isKeyDown(Key::W));
    CHECK(input.wasKeyPressed(Key::W));
    CHECK_FALSE(input.wasKeyReleased(Key::W));
    CHECK_FALSE(input.isKeyDown(Key::S));

    input.beginFrame(); // the key stays down, the transition is gone
    CHECK(input.isKeyDown(Key::W));
    CHECK_FALSE(input.wasKeyPressed(Key::W));

    input.onKey(Key::W, false);
    CHECK_FALSE(input.isKeyDown(Key::W));
    CHECK(input.wasKeyReleased(Key::W));
    CHECK_FALSE(input.wasKeyPressed(Key::W));

    input.beginFrame();
    CHECK_FALSE(input.wasKeyReleased(Key::W));
}

TEST_CASE("Input: a press and a release in the same frame keep both transitions")
{
    Input input;
    input.onKey(Key::Space, true);
    input.onKey(Key::Space, false);
    CHECK_FALSE(input.isKeyDown(Key::Space));
    CHECK(input.wasKeyPressed(Key::Space));
    CHECK(input.wasKeyReleased(Key::Space));

    input.beginFrame();
    CHECK_FALSE(input.wasKeyPressed(Key::Space));
    CHECK_FALSE(input.wasKeyReleased(Key::Space));
}

TEST_CASE("Input: events that do not change the key state are ignored")
{
    Input input;
    input.onKey(Key::A, true);
    input.beginFrame();
    input.onKey(Key::A, true); // still held: not a new press
    CHECK(input.isKeyDown(Key::A));
    CHECK_FALSE(input.wasKeyPressed(Key::A));

    input.onKey(Key::B, false); // never pressed: not a release
    CHECK_FALSE(input.isKeyDown(Key::B));
    CHECK_FALSE(input.wasKeyReleased(Key::B));
}

TEST_CASE("Input: reset() releases every key and mouse button")
{
    Input input;
    input.onKey(Key::LeftShift, true);
    input.onKey(Key::D, true);
    input.onMouseButton(MouseButton::Right, true);
    input.beginFrame();

    input.reset(); // focus lost
    CHECK_FALSE(input.isKeyDown(Key::LeftShift));
    CHECK_FALSE(input.isKeyDown(Key::D));
    CHECK_FALSE(input.isMouseButtonDown(MouseButton::Right));
    CHECK(input.wasKeyReleased(Key::LeftShift));
    CHECK(input.wasKeyReleased(Key::D));
    CHECK(input.wasMouseButtonReleased(MouseButton::Right));
    CHECK_FALSE(input.wasKeyReleased(Key::E)); // only what was down gets released
    CHECK_FALSE(input.wasMouseButtonReleased(MouseButton::Left));

    input.beginFrame();
    CHECK_FALSE(input.wasKeyReleased(Key::LeftShift));
    CHECK_FALSE(input.wasMouseButtonReleased(MouseButton::Right));
}

TEST_CASE("Input: mouse button press and release")
{
    Input input;
    input.onMouseButton(MouseButton::Left, true);
    input.onMouseButton(MouseButton::X2, true);
    CHECK(input.isMouseButtonDown(MouseButton::Left));
    CHECK(input.wasMouseButtonPressed(MouseButton::Left));
    CHECK(input.isMouseButtonDown(MouseButton::X2));
    CHECK_FALSE(input.isMouseButtonDown(MouseButton::Middle));

    input.beginFrame();
    CHECK(input.isMouseButtonDown(MouseButton::Left));
    CHECK_FALSE(input.wasMouseButtonPressed(MouseButton::Left));

    input.onMouseButton(MouseButton::Left, false);
    CHECK_FALSE(input.isMouseButtonDown(MouseButton::Left));
    CHECK(input.wasMouseButtonReleased(MouseButton::Left));
    CHECK_FALSE(input.wasMouseButtonPressed(MouseButton::Left));
    CHECK(input.isMouseButtonDown(MouseButton::X2));
}

TEST_CASE("Input: mouse motion and wheel accumulate within a frame")
{
    Input input;
    // Exact binary fractions, so exact comparisons are safe.
    input.onMouseMove(10.0f, 20.0f, 1.5f, -2.0f);
    input.onMouseMove(12.0f, 18.5f, 2.0f, -1.5f);
    input.onMouseWheel(1.0f);
    input.onMouseWheel(-0.25f);
    CHECK(input.mouseX() == 12.0f);
    CHECK(input.mouseY() == 18.5f);
    CHECK(input.mouseDeltaX() == 3.5f);
    CHECK(input.mouseDeltaY() == -3.5f);
    CHECK(input.wheelDelta() == 0.75f);

    input.beginFrame(); // deltas restart, the position stays
    CHECK(input.mouseDeltaX() == 0.0f);
    CHECK(input.mouseDeltaY() == 0.0f);
    CHECK(input.wheelDelta() == 0.0f);
    CHECK(input.mouseX() == 12.0f);
    CHECK(input.mouseY() == 18.5f);
}

TEST_CASE("Input: Unknown and out-of-range keys are ignored")
{
    Input input;
    const Key outOfRange = static_cast<Key>(kay::platform::kKeyCount + 4u); // would alias Key::A if wrapped
    const Key largest = static_cast<Key>(0xFFFFu);
    input.onKey(Key::Unknown, true);
    input.onKey(outOfRange, true);
    input.onKey(largest, true);

    CHECK_FALSE(input.isKeyDown(Key::Unknown));
    CHECK_FALSE(input.wasKeyPressed(Key::Unknown));
    CHECK_FALSE(input.isKeyDown(outOfRange));
    CHECK_FALSE(input.wasKeyPressed(outOfRange));
    CHECK_FALSE(input.isKeyDown(largest));
    CHECK_FALSE(input.wasKeyPressed(largest));

    kay::u32 changedKeys = 0;
    for (kay::u32 value = 0; value < kay::platform::kKeyCount; ++value)
    {
        const Key key = static_cast<Key>(value);
        if (input.isKeyDown(key) || input.wasKeyPressed(key))
        {
            ++changedKeys;
        }
    }
    CHECK(changedKeys == 0u);
}

TEST_CASE("Input: the text typed in a frame accumulates, and the next frame starts empty")
{
    Input input;
    CHECK(input.text().empty());
    input.onText("ab");
    input.onText("\xC3\xA8"); // "è", in UTF-8 as SDL sends it
    CHECK(input.text() == "ab\xC3\xA8");
    input.reset(); // releasing the keys keeps the text
    CHECK(input.text() == "ab\xC3\xA8");
    input.beginFrame();
    CHECK(input.text().empty());
}

TEST_CASE("Input: Key values are USB HID usage IDs")
{
    CHECK(static_cast<kay::u32>(Key::A) == 4u);
    CHECK(static_cast<kay::u32>(Key::Z) == 29u);
    CHECK(static_cast<kay::u32>(Key::Num1) == 30u);
    CHECK(static_cast<kay::u32>(Key::Num0) == 39u);
    CHECK(static_cast<kay::u32>(Key::Escape) == 41u);
    CHECK(static_cast<kay::u32>(Key::F1) == 58u);
    CHECK(static_cast<kay::u32>(Key::F12) == 69u);
    CHECK(static_cast<kay::u32>(Key::Up) == 82u);
    CHECK(static_cast<kay::u32>(Key::NonUsHash) == 50u);
    CHECK(static_cast<kay::u32>(Key::NumLock) == 83u);
    CHECK(static_cast<kay::u32>(Key::KeypadEnter) == 88u);
    CHECK(static_cast<kay::u32>(Key::Keypad9) == 97u);
    CHECK(static_cast<kay::u32>(Key::Keypad0) == 98u);
    CHECK(static_cast<kay::u32>(Key::NonUsBackslash) == 100u);
    CHECK(static_cast<kay::u32>(Key::Menu) == 101u);
    CHECK(static_cast<kay::u32>(Key::LeftCtrl) == 224u);
    CHECK(static_cast<kay::u32>(Key::RightSuper) == 231u);
    CHECK(kay::platform::kKeyCount == 512u);
    CHECK(static_cast<kay::u32>(MouseButton::X2) + 1u == kay::platform::kMouseButtonCount);
}

TEST_CASE("Input: the names of keys and buttons, and back")
{
    CHECK(kay::platform::toString(Key::W) == "W");
    CHECK(kay::platform::toString(Key::Num1) == "Num1");
    CHECK(kay::platform::toString(Key::LeftCtrl) == "LeftCtrl");
    CHECK(kay::platform::toString(MouseButton::X2) == "X2");
    CHECK(kay::platform::toString(GamepadButton::DpadRight) == "DpadRight");
    CHECK(kay::platform::toString(Key::Unknown) == "Unknown");
    CHECK((kay::platform::keyFromName("space") == Key::Space));
    CHECK((kay::platform::mouseButtonFromName("RIGHT") == MouseButton::Right));
    CHECK((kay::platform::gamepadButtonFromName("South") == GamepadButton::South));
    CHECK_FALSE(kay::platform::keyFromName("Unknown").has_value());
    CHECK_FALSE(kay::platform::keyFromName("").has_value());
    CHECK_FALSE(kay::platform::gamepadButtonFromName("A").has_value());

    // Every name leads back to its key, and the keys of the keyboard have one: those of the three groups of
    // codes that the enumeration covers.
    kay::u32 named = 0;
    kay::u32 wrong = 0;
    for (kay::u32 value = 0; value < kay::platform::kKeyCount; ++value)
    {
        const Key key = static_cast<Key>(value);
        const std::string name(kay::platform::toString(key));
        const bool isNamed = name != "Unknown";
        named += isNamed ? 1u : 0u;
        const bool inGroups = (value >= 4 && value <= 101) || (value >= 224 && value <= 231);
        wrong += isNamed != inGroups || (isNamed && kay::platform::keyFromName(name) != key) ? 1u : 0u;
    }
    CHECK(named == 106);
    CHECK(wrong == 0);
}

TEST_CASE("Input: the buttons and the axes of a gamepad")
{
    Input input;
    CHECK(input.activeGamepad() == nullptr);
    input.onGamepadButton(7, GamepadButton::South, true); // of nobody
    CHECK_FALSE(input.wasGamepadButtonPressed(GamepadButton::South));

    input.onGamepadConnected(GamepadInfo{7, "Test pad", GamepadType::Xbox, true});
    input.onGamepadConnected(GamepadInfo{7, "Again", GamepadType::Other, false}); // already there
    REQUIRE(input.activeGamepad() != nullptr);
    CHECK(input.activeGamepad()->name == "Test pad");
    CHECK(input.gamepadCount() == 1);

    input.onGamepadButton(7, GamepadButton::South, true);
    CHECK(input.isGamepadButtonDown(GamepadButton::South));
    CHECK(input.wasGamepadButtonPressed(GamepadButton::South));
    CHECK_FALSE(input.isGamepadButtonDown(GamepadButton::East));
    input.beginFrame();
    CHECK(input.isGamepadButtonDown(GamepadButton::South));
    CHECK_FALSE(input.wasGamepadButtonPressed(GamepadButton::South));
    input.onGamepadButton(7, GamepadButton::South, false);
    CHECK(input.wasGamepadButtonReleased(GamepadButton::South));

    input.onGamepadAxis(7, GamepadAxis::LeftX, -0.75f);
    input.onGamepadAxis(7, GamepadAxis::RightTrigger, 3.0f);
    input.onGamepadAxis(7, GamepadAxis::LeftTrigger, -1.0f);
    CHECK(input.gamepadAxis(GamepadAxis::LeftX) == -0.75f);
    CHECK(input.gamepadAxis(GamepadAxis::RightTrigger) == 1.0f);
    CHECK(input.gamepadAxis(GamepadAxis::LeftTrigger) == 0.0f);
    input.beginFrame(); // a stick stays where it is
    CHECK(input.gamepadAxis(GamepadAxis::LeftX) == -0.75f);
    // Buttons that the engine does not have.
    input.onGamepadButton(7, static_cast<GamepadButton>(200), true);
    input.onGamepadAxis(7, static_cast<GamepadAxis>(200), 1.0f);
    CHECK_FALSE(input.isGamepadButtonDown(static_cast<GamepadButton>(200)));
    CHECK(input.gamepadAxis(static_cast<GamepadAxis>(200)) == 0.0f);
}

TEST_CASE("Input: a gamepad that goes away, and the focus lost, release what was held")
{
    Input input;
    input.onGamepadConnected(GamepadInfo{1, "First", GamepadType::Other, false});
    input.onGamepadConnected(GamepadInfo{2, "Second", GamepadType::PlayStation, true});
    CHECK(input.activeGamepad()->name == "First");
    input.onGamepadAxis(2, GamepadAxis::LeftY, 0.2f); // a stick that does not rest at 0 is not somebody
    CHECK(input.activeGamepad()->name == "First");
    input.onGamepadButton(2, GamepadButton::Start, true);
    CHECK(input.activeGamepad()->name == "Second");
    // The axis of the one that has moved it farthest.
    input.onGamepadAxis(1, GamepadAxis::LeftY, -0.6f);
    CHECK(input.gamepadAxis(GamepadAxis::LeftY) == -0.6f);
    CHECK(input.activeGamepad()->name == "First");
    input.beginFrame();

    input.onGamepadDisconnected(2);
    CHECK(input.wasGamepadButtonReleased(GamepadButton::Start));
    CHECK_FALSE(input.isGamepadButtonDown(GamepadButton::Start));
    CHECK(input.gamepadCount() == 1);
    input.onGamepadButton(1, GamepadButton::West, true);
    input.beginFrame();
    input.reset();
    CHECK(input.wasGamepadButtonReleased(GamepadButton::West));
    CHECK(input.gamepadAxis(GamepadAxis::LeftY) == 0.0f);
    CHECK(input.gamepadCount() == 1); // still connected
    input.onGamepadDisconnected(1);
    CHECK(input.activeGamepad() == nullptr);
}
