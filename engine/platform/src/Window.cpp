// SPDX-License-Identifier: MIT
#include "kay/platform/Window.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace kay::platform
{
namespace
{

// SDL takes int sizes: clamp, so an absurd request fails in SDL with a clear error instead of wrapping.
[[nodiscard]] int toSdlSize(u32 value)
{
    constexpr auto kMaxSize = static_cast<u32>(std::numeric_limits<int>::max());
    return static_cast<int>(std::min(value, kMaxSize));
}

// Drawable size in pixels, which is larger than the window size on HiDPI displays.
[[nodiscard]] Extent2D queryPixelSize(SDL_Window* window)
{
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height))
    {
        logWarn("SDL_GetWindowSizeInPixels failed: {}", SDL_GetError());
    }
    return Extent2D{static_cast<u32>(std::max(width, 0)), static_cast<u32>(std::max(height, 0))};
}

// Maps a [0, 1] channel to 8 bits with rounding. NaN maps to 0: converting NaN to an integer is undefined.
[[nodiscard]] u8 toColorByte(f32 value)
{
    if (!(value > 0.0f))
    {
        return 0;
    }
    if (value >= 1.0f)
    {
        return 255;
    }
    return static_cast<u8>(value * 255.0f + 0.5f);
}

} // namespace

// The Platform parameter only proves that SDL video is initialized; nothing else is needed from it.
std::optional<Window> Window::create(Platform& /*platform*/, const WindowDesc& desc)
{
    // No SDL_WINDOW_VULKAN yet: M0 presents through the software window surface (see presentSolidColor).
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (desc.resizable)
    {
        flags |= SDL_WINDOW_RESIZABLE;
    }

    SDL_Window* const sdlWindow =
        SDL_CreateWindow(desc.title.c_str(), toSdlSize(desc.width), toSdlSize(desc.height), flags);
    if (sdlWindow == nullptr)
    {
        logError("SDL_CreateWindow failed: {}", SDL_GetError());
        return std::nullopt;
    }

    // From here on the local owns the SDL window, so every early return destroys it.
    Window window;
    window.m_window = sdlWindow;
    window.m_id = SDL_GetWindowID(sdlWindow);
    if (window.m_id == 0)
    {
        logError("SDL_GetWindowID failed: {}", SDL_GetError());
        return std::nullopt;
    }
    window.m_pixelSize = queryPixelSize(sdlWindow);
    window.m_minimized = (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED) != 0;

    logDebug("Window {} created: {}x{} pixels", window.m_id, window.m_pixelSize.width,
             window.m_pixelSize.height);
    return window;
}

Window::~Window()
{
    if (m_window != nullptr)
    {
        SDL_DestroyWindow(m_window);
    }
}

Window::Window(Window&& other) noexcept
    : m_window(std::exchange(other.m_window, nullptr)), m_id(std::exchange(other.m_id, 0u)),
      m_pixelSize(other.m_pixelSize), m_closeRequested(other.m_closeRequested),
      m_minimized(other.m_minimized), m_resized(other.m_resized),
      m_presentErrorLogged(other.m_presentErrorLogged)
{
}

Window& Window::operator=(Window&& other) noexcept
{
    if (this != &other)
    {
        if (m_window != nullptr)
        {
            SDL_DestroyWindow(m_window);
        }
        m_window = std::exchange(other.m_window, nullptr);
        m_id = std::exchange(other.m_id, 0u);
        m_pixelSize = other.m_pixelSize;
        m_closeRequested = other.m_closeRequested;
        m_minimized = other.m_minimized;
        m_resized = other.m_resized;
        m_presentErrorLogged = other.m_presentErrorLogged;
    }
    return *this;
}

bool Window::shouldClose() const
{
    return m_closeRequested;
}

void Window::requestClose()
{
    m_closeRequested = true;
}

Extent2D Window::pixelSize() const
{
    return m_pixelSize;
}

bool Window::isMinimized() const
{
    return m_minimized;
}

bool Window::consumeResized()
{
    return std::exchange(m_resized, false);
}

u32 Window::id() const
{
    return m_id;
}

void Window::setTitle(std::string_view title)
{
    KAY_ASSERT(m_window != nullptr);
    const std::string terminated(title); // SDL needs a NUL-terminated string
    if (!SDL_SetWindowTitle(m_window, terminated.c_str()))
    {
        logWarn("SDL_SetWindowTitle failed: {}", SDL_GetError());
    }
}

bool Window::setRelativeMouseMode(bool enabled)
{
    KAY_ASSERT(m_window != nullptr);
    if (!SDL_SetWindowRelativeMouseMode(m_window, enabled))
    {
        logError("SDL_SetWindowRelativeMouseMode({}) failed: {}", enabled, SDL_GetError());
        return false;
    }
    return true;
}

bool Window::presentSolidColor(f32 red, f32 green, f32 blue)
{
    KAY_ASSERT(m_window != nullptr);

    // Fetched every frame: SDL invalidates the window surface when the window is resized.
    SDL_Surface* const surface = SDL_GetWindowSurface(m_window);
    bool presented = false;
    if (surface != nullptr)
    {
        const u32 color = SDL_MapSurfaceRGB(surface, toColorByte(red), toColorByte(green), toColorByte(blue));
        presented = SDL_FillSurfaceRect(surface, nullptr, color) && SDL_UpdateWindowSurface(m_window);
    }

    // Logged only once: this runs every frame and the cause does not change from one frame to the next.
    if (!presented && !m_presentErrorLogged)
    {
        logError("Window::presentSolidColor failed: {}", SDL_GetError());
        m_presentErrorLogged = true;
    }
    return presented;
}

} // namespace kay::platform
