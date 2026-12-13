// SPDX-License-Identifier: MIT
#include "kay/platform/Input.h"

#include <bitset>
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
}

void Input::reset()
{
    // Whatever is still held is reported as released this frame, so gameplay sees a normal release edge
    // instead of a key that stays stuck after the release event went to another window.
    m_keysReleased |= m_keysDown;
    m_keysDown.reset();
    m_buttonsReleased |= m_buttonsDown;
    m_buttonsDown.reset();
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

} // namespace kay::platform
