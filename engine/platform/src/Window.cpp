// SPDX-License-Identifier: MIT
#include "kay/platform/Window.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_vulkan.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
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

// Size in window coordinates, the coordinates of mouse events.
[[nodiscard]] Extent2D queryWindowSize(SDL_Window* window)
{
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSize(window, &width, &height))
    {
        logWarn("SDL_GetWindowSize failed: {}", SDL_GetError());
    }
    return Extent2D{static_cast<u32>(std::max(width, 0)), static_cast<u32>(std::max(height, 0))};
}

} // namespace

// The Platform parameter only proves that SDL video is initialized; nothing else is needed from it.
std::optional<Window> Window::create(Platform& /*platform*/, const WindowDesc& desc)
{
    KAY_PROFILE_ZONE("Create window");
    // Every window is a Vulkan window: rhi presents to it through a swapchain. The flag also makes SDL load
    // the Vulkan loader, which vulkanInstanceExtensions() needs.
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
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
    window.m_size = queryWindowSize(sdlWindow);
    window.m_minimized = (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED) != 0;
    // SDL 3 does not send text by default; make sure, since the state is per window.
    if (SDL_TextInputActive(sdlWindow) && !SDL_StopTextInput(sdlWindow))
    {
        logWarn("SDL_StopTextInput failed: {}", SDL_GetError());
    }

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
      m_pixelSize(other.m_pixelSize), m_size(other.m_size), m_closeRequested(other.m_closeRequested),
      m_minimized(other.m_minimized), m_resized(other.m_resized), m_textInput(other.m_textInput)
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
        m_size = other.m_size;
        m_closeRequested = other.m_closeRequested;
        m_minimized = other.m_minimized;
        m_resized = other.m_resized;
        m_textInput = other.m_textInput;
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

void Window::cancelClose()
{
    m_closeRequested = false;
}

Extent2D Window::pixelSize() const
{
    return m_pixelSize;
}

Extent2D Window::size() const
{
    return m_size;
}

bool Window::isMinimized() const
{
    return m_minimized;
}

bool Window::hasFocus() const
{
    KAY_ASSERT(m_window != nullptr);
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

f32 Window::displayRefreshRate() const
{
    KAY_ASSERT(m_window != nullptr);
    // Both calls fail only when there is no display; the mode's rate is 0 when the system does not give one.
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
    if (display == 0)
    {
        return 0.0f;
    }
    const SDL_DisplayMode* const mode = SDL_GetCurrentDisplayMode(display);
    // NaN fails the comparison too.
    return mode != nullptr && mode->refresh_rate > 0.0f ? mode->refresh_rate : 0.0f;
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

bool Window::setTextInput(bool enabled)
{
    KAY_ASSERT(m_window != nullptr);
    if (enabled == m_textInput)
    {
        return true;
    }
    if (enabled ? !SDL_StartTextInput(m_window) : !SDL_StopTextInput(m_window))
    {
        logError("{} failed: {}", enabled ? "SDL_StartTextInput" : "SDL_StopTextInput", SDL_GetError());
        return false;
    }
    m_textInput = enabled;
    return true;
}

bool Window::isTextInputEnabled() const
{
    return m_textInput;
}

void Window::setSize(u32 width, u32 height)
{
    KAY_ASSERT(m_window != nullptr);
    if (!SDL_SetWindowSize(m_window, toSdlSize(width), toSdlSize(height)))
    {
        logWarn("SDL_SetWindowSize({}, {}) failed: {}", width, height, SDL_GetError());
    }
}

std::span<const char* const> Window::vulkanInstanceExtensions() const
{
    KAY_ASSERT(m_window != nullptr);
    Uint32 count = 0;
    const char* const* const names = SDL_Vulkan_GetInstanceExtensions(&count);
    if (names == nullptr)
    {
        logError("SDL_Vulkan_GetInstanceExtensions failed: {}", SDL_GetError());
        return {};
    }
    return {names, count};
}

std::optional<u64> Window::createVulkanSurface(void* vkInstance) const
{
    KAY_ASSERT(m_window != nullptr);
    KAY_ASSERT(vkInstance != nullptr);
    // SDL_vulkan.h declares the two handle types itself, so no Vulkan header is needed here. VkSurfaceKHR is
    // a pointer on 64-bit targets and a uint64_t elsewhere: bit_cast fits both.
    VkSurfaceKHR surface{};
    if (!SDL_Vulkan_CreateSurface(m_window, static_cast<VkInstance>(vkInstance), nullptr, &surface))
    {
        logError("SDL_Vulkan_CreateSurface failed: {}", SDL_GetError());
        return std::nullopt;
    }
    return std::bit_cast<u64>(surface);
}

} // namespace kay::platform
