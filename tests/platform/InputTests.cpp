// SPDX-License-Identifier: MIT
// Tests for kay::platform::Input, the SDL-free input state that Platform::pumpEvents feeds every frame.

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Input.h"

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
