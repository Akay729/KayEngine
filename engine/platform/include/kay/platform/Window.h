// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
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

// An OS window. Platform::pumpEvents keeps its state (close request, size, minimized) up to date.
// Main thread only (SDL requirement). Destroy every Window before the Platform that created it.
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
    // Drawable size in pixels (HiDPI aware).
    [[nodiscard]] Extent2D pixelSize() const;
    // True while the window is minimized: there is nothing to render into.
    [[nodiscard]] bool isMinimized() const;
    // True once after each pixel-size change (e.g. to recreate the swapchain).
    [[nodiscard]] bool consumeResized();
    // SDL window id, used to route events.
    [[nodiscard]] u32 id() const;
    // Sets the title bar text (UTF-8).
    void setTitle(std::string_view title);
    // Hides and confines the cursor and reports relative motion only; returns false (and logs) on failure.
    bool setRelativeMouseMode(bool enabled);
    // TEMPORARY (M0 only): fills the window with a solid color through SDL's software window surface.
    // Wayland shows a window only after a buffer has been committed, and nothing renders yet. Removed in M1
    // when the Vulkan swapchain presents.
    bool presentSolidColor(f32 red, f32 green, f32 blue);

private:
    Window() = default;
    friend class Platform;

    SDL_Window* m_window = nullptr;
    u32 m_id = 0;
    Extent2D m_pixelSize;
    bool m_closeRequested = false;
    bool m_minimized = false;
    bool m_resized = false;
    bool m_presentErrorLogged = false;
};

} // namespace kay::platform
