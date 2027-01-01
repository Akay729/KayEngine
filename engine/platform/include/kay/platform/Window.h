// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

struct SDL_Window;

namespace kay::platform
{

class Platform;

// A size in pixels.
struct Extent2D
{
    u32 width = 0;
    u32 height = 0;

    friend constexpr bool operator==(Extent2D, Extent2D) = default;
};

struct WindowDesc
{
    std::string title = "KayEngine";
    u32 width = 1280; // window coordinates: the pixel size can be larger on HiDPI displays
    u32 height = 720;
    bool resizable = true;
};

// An OS window that Vulkan can present to. Platform::pumpEvents keeps its state (close request, size,
// minimized) up to date. Main thread only (SDL requirement). Destroy every Window before the Platform that
// created it.
class Window
{
public:
    // Creates and shows a window; logs SDL_GetError() and returns nullopt on failure.
    [[nodiscard]] static std::optional<Window> create(Platform& platform, const WindowDesc& desc);
    ~Window();
    Window(Window&& other) noexcept;
    Window& operator=(Window&& other) noexcept;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // True once the user or the program asked to close the window.
    [[nodiscard]] bool shouldClose() const;
    // Asks the main loop to close the window.
    void requestClose();
    // Goes on all the same: whoever asked has changed their mind, when the program asked them about something
    // that is not saved.
    void cancelClose();
    // Drawable size in pixels (HiDPI aware).
    [[nodiscard]] Extent2D pixelSize() const;
    // Size in window coordinates, those of the mouse (Input::mouseX). On a HiDPI display it is smaller than
    // pixelSize: with a scale of 2, 1280x720 in window coordinates are 2560x1440 pixels.
    [[nodiscard]] Extent2D size() const;
    // True while the window is minimized: there is nothing to render into.
    [[nodiscard]] bool isMinimized() const;
    // True while the window has the keyboard: the user is in it, and not in another program.
    [[nodiscard]] bool hasFocus() const;
    // Refresh rate in Hz of the display the window is on, for example 143.998; 0 when the window system does
    // not say. It changes when the window moves to another display: ask for it when needed (it costs little)
    // instead of keeping it.
    [[nodiscard]] f32 displayRefreshRate() const;
    // True once after each pixel-size change (e.g. to recreate the swapchain).
    [[nodiscard]] bool consumeResized();
    // SDL window id, used to route events.
    [[nodiscard]] u32 id() const;
    // Sets the title bar text (UTF-8).
    void setTitle(std::string_view title);
    // Asks for a new size in window coordinates. The window system may adjust or ignore the request (a tiling
    // compositor, a maximized window); the resulting pixel size arrives through Platform::pumpEvents.
    void setSize(u32 width, u32 height);
    // Hides and confines the cursor and reports relative motion only; returns false (and logs) on failure.
    bool setRelativeMouseMode(bool enabled);
    // Starts or stops accepting text (Input::text). Off when the window is created: turn it on only while a
    // text field has the focus, because on some systems it also opens an input method or an on-screen
    // keyboard. Returns false (and logs) on failure; calling it again with the current state does nothing.
    bool setTextInput(bool enabled);
    // True while the window accepts text.
    [[nodiscard]] bool isTextInputEnabled() const;

    // Vulkan bridge, used by rhi. The types are opaque so that platform's public headers never include
    // Vulkan.
    //
    // Instance extensions the window system needs for presenting: VK_KHR_surface plus the platform's own.
    // Empty (and logged) on failure. The names stay valid while the window exists.
    [[nodiscard]] std::span<const char* const> vulkanInstanceExtensions() const;
    // Creates a VkSurfaceKHR for this window. `vkInstance` is the VkInstance, created with the extensions
    // above; the result is the VkSurfaceKHR handle, nullopt (and logged) on failure. The caller owns the
    // surface and must destroy it before this window.
    [[nodiscard]] std::optional<u64> createVulkanSurface(void* vkInstance) const;

private:
    Window() = default;
    friend class Platform;

    SDL_Window* m_window = nullptr;
    u32 m_id = 0;
    Extent2D m_pixelSize;
    Extent2D m_size; // window coordinates
    bool m_closeRequested = false;
    bool m_minimized = false;
    bool m_resized = false;
    bool m_textInput = false;
};

} // namespace kay::platform
