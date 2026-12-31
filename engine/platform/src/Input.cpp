// SPDX-License-Identifier: MIT
#include "kay/platform/Input.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <string_view>

#include "kay/core/Types.h"

namespace kay::platform
{
namespace
{

// Unknown (SDL's value for unmapped keys) and anything past the bitsets are never tracked.
[[nodiscard]] constexpr bool isTracked(Key key)
{
    return key != Key::Unknown && static_cast<u32>(key) < kKeyCount;
}

[[nodiscard]] constexpr bool isTracked(MouseButton button)
{
    return static_cast<u32>(button) < kMouseButtonCount;
}

[[nodiscard]] constexpr bool isTracked(GamepadButton button)
{
    return static_cast<u32>(button) < kGamepadButtonCount;
}

// A stick or a trigger pushed this far is somebody using the gamepad, not a stick that does not go back to 0.
constexpr f32 kAxisInUse = 0.5f;

// Applies one physical transition. Only a real change of the held state produces an edge, so a second
// press of a held key, or a release of a key that is not held, changes nothing.
template <usize N>
void applyTransition(std::bitset<N>& held, std::bitset<N>& pressed, std::bitset<N>& released, usize index,
                     bool down)
{
    const bool wasHeld = held[index];
    if (wasHeld == down)
    {
        return;
    }
    held[index] = down;
    if (down)
    {
        pressed[index] = true;
    }
    else
    {
        released[index] = true;
    }
}

} // namespace

void Input::beginFrame()
{
    m_keysPressed.reset();
    m_keysReleased.reset();
    m_buttonsPressed.reset();
    m_buttonsReleased.reset();
    m_mouseDeltaX = 0.0f;
    m_mouseDeltaY = 0.0f;
    m_wheelDelta = 0.0f;
    m_text.clear();
    m_gamepadPressed.reset();
    m_gamepadReleased.reset();
}

void Input::reset()
{
    // Whatever is still held is reported as released this frame, so gameplay sees a normal release edge
    // instead of a key that stays stuck after the release event went to another window.
    m_keysReleased |= m_keysDown;
    m_keysDown.reset();
    m_buttonsReleased |= m_buttonsDown;
    m_buttonsDown.reset();
    for (Gamepad& gamepad : m_gamepads)
    {
        m_gamepadReleased |= gamepad.down;
        gamepad.down.reset();
        gamepad.axes.fill(0.0f);
    }
}

void Input::onKey(Key key, bool down)
{
    if (isTracked(key))
    {
        applyTransition(m_keysDown, m_keysPressed, m_keysReleased, static_cast<usize>(key), down);
    }
}

void Input::onMouseButton(MouseButton button, bool down)
{
    if (isTracked(button))
    {
        applyTransition(m_buttonsDown, m_buttonsPressed, m_buttonsReleased, static_cast<usize>(button), down);
    }
}

void Input::onMouseMove(f32 x, f32 y, f32 deltaX, f32 deltaY)
{
    m_mouseX = x;
    m_mouseY = y;
    m_mouseDeltaX += deltaX;
    m_mouseDeltaY += deltaY;
}

void Input::onMouseWheel(f32 deltaY)
{
    m_wheelDelta += deltaY;
}

void Input::onText(std::string_view utf8)
{
    m_text += utf8;
}

Input::Gamepad* Input::findGamepad(GamepadId id)
{
    const auto found = std::ranges::find(m_gamepads, id, [](const Gamepad& pad) { return pad.info.id; });
    return found != m_gamepads.end() ? &*found : nullptr;
}

void Input::onGamepadConnected(const GamepadInfo& info)
{
    if (info.id == kNoGamepad || findGamepad(info.id) != nullptr)
    {
        return;
    }
    m_gamepads.push_back({info, {}, {}});
    if (m_activeGamepad == kNoGamepad)
    {
        m_activeGamepad = info.id;
    }
}

void Input::onGamepadDisconnected(GamepadId id)
{
    const Gamepad* const gamepad = findGamepad(id);
    if (gamepad == nullptr)
    {
        return;
    }
    m_gamepadReleased |= gamepad->down;
    m_gamepads.erase(m_gamepads.begin() + (gamepad - m_gamepads.data()));
    if (m_activeGamepad == id)
    {
        m_activeGamepad = m_gamepads.empty() ? kNoGamepad : m_gamepads.front().info.id;
    }
}

void Input::onGamepadButton(GamepadId id, GamepadButton button, bool down)
{
    Gamepad* const gamepad = findGamepad(id);
    if (gamepad == nullptr || !isTracked(button))
    {
        return;
    }
    applyTransition(gamepad->down, m_gamepadPressed, m_gamepadReleased, static_cast<usize>(button), down);
    if (down)
    {
        m_activeGamepad = id;
    }
}

void Input::onGamepadAxis(GamepadId id, GamepadAxis axis, f32 value)
{
    Gamepad* const gamepad = findGamepad(id);
    if (gamepad == nullptr || static_cast<u32>(axis) >= kGamepadAxisCount)
    {
        return;
    }
    const bool trigger = axis == GamepadAxis::LeftTrigger || axis == GamepadAxis::RightTrigger;
    gamepad->axes[static_cast<usize>(axis)] = std::clamp(value, trigger ? 0.0f : -1.0f, 1.0f);
    if (std::abs(value) > kAxisInUse)
    {
        m_activeGamepad = id;
    }
}

bool Input::isKeyDown(Key key) const
{
    return isTracked(key) && m_keysDown[static_cast<usize>(key)];
}

bool Input::wasKeyPressed(Key key) const
{
    return isTracked(key) && m_keysPressed[static_cast<usize>(key)];
}

bool Input::wasKeyReleased(Key key) const
{
    return isTracked(key) && m_keysReleased[static_cast<usize>(key)];
}

bool Input::isMouseButtonDown(MouseButton button) const
{
    return isTracked(button) && m_buttonsDown[static_cast<usize>(button)];
}

bool Input::wasMouseButtonPressed(MouseButton button) const
{
    return isTracked(button) && m_buttonsPressed[static_cast<usize>(button)];
}

bool Input::wasMouseButtonReleased(MouseButton button) const
{
    return isTracked(button) && m_buttonsReleased[static_cast<usize>(button)];
}

f32 Input::mouseX() const
{
    return m_mouseX;
}

f32 Input::mouseY() const
{
    return m_mouseY;
}

f32 Input::mouseDeltaX() const
{
    return m_mouseDeltaX;
}

f32 Input::mouseDeltaY() const
{
    return m_mouseDeltaY;
}

f32 Input::wheelDelta() const
{
    return m_wheelDelta;
}

std::string_view Input::text() const
{
    return m_text;
}

bool Input::isGamepadButtonDown(GamepadButton button) const
{
    return isTracked(button) && std::ranges::any_of(m_gamepads, [button](const Gamepad& gamepad)
                                                    { return gamepad.down[static_cast<usize>(button)]; });
}

bool Input::wasGamepadButtonPressed(GamepadButton button) const
{
    return isTracked(button) && m_gamepadPressed[static_cast<usize>(button)];
}

bool Input::wasGamepadButtonReleased(GamepadButton button) const
{
    return isTracked(button) && m_gamepadReleased[static_cast<usize>(button)];
}

f32 Input::gamepadAxis(GamepadAxis axis) const
{
    f32 farthest = 0.0f;
    if (static_cast<u32>(axis) < kGamepadAxisCount)
    {
        for (const Gamepad& gamepad : m_gamepads)
        {
            const f32 value = gamepad.axes[static_cast<usize>(axis)];
            farthest = std::abs(value) > std::abs(farthest) ? value : farthest;
        }
    }
    return farthest;
}

const GamepadInfo* Input::activeGamepad() const
{
    const auto found =
        std::ranges::find(m_gamepads, m_activeGamepad, [](const Gamepad& pad) { return pad.info.id; });
    return found != m_gamepads.end() ? &found->info : nullptr;
}

} // namespace kay::platform
