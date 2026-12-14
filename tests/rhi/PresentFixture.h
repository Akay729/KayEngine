// SPDX-License-Identifier: MIT
// Platform, window and device for the tests that render frames. The window uses SDL's "offscreen" video
// driver, which needs no display: SDL creates the surface through VK_EXT_headless_surface. To run the tests
// against a real window instead, set SDL_VIDEO_DRIVER (wayland, x11), which takes precedence over the driver
// asked for here.
#pragma once

#include <optional>

#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Device.h"

namespace kay::tests
{

inline constexpr u32 kWindowWidth = 320;
inline constexpr u32 kWindowHeight = 240;
// Attempts PresentFixture::beginFrame makes before it gives up on a frame.
inline constexpr u32 kFrameAttempts = 10;

// Members are destroyed in reverse order: device, window, platform.
struct PresentFixture
{
    std::optional<platform::Platform> platform;
    std::optional<platform::Window> window;
    std::optional<rhi::Device> device;
    platform::Input input;

    [[nodiscard]] bool create(bool vsync)
    {
        platform::PlatformDesc platformDesc;
        platformDesc.appName = "kay-tests";
        platformDesc.videoDriver = "offscreen";
        platform = platform::Platform::create(platformDesc);
        if (!platform)
        {
            return false;
        }

        platform::WindowDesc windowDesc;
        windowDesc.title = "kay-tests";
        windowDesc.width = kWindowWidth;
        windowDesc.height = kWindowHeight;
        window = platform::Window::create(*platform, windowDesc);
        if (!window)
        {
            return false;
        }

        rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        deviceDesc.window = &*window;
        deviceDesc.vsync = vsync;
        device = rhi::Device::create(deviceDesc);
        return device.has_value();
    }

    // Processes window events, then starts a frame. A frame the device skips is tried again, as a frame loop
    // would, up to kFrameAttempts times: a compositor that slows FIFO presentation down can hold every
    // swapchain image longer than beginFrame waits for one (100 ms). KWin does so while it captures the
    // screen (ARCHITECTURE.md §9). False when the device skipped every attempt.
    [[nodiscard]] bool beginFrame()
    {
        for (u32 attempt = 0; attempt < kFrameAttempts; ++attempt)
        {
            platform->pumpEvents(*window, input);
            if (device->beginFrame(window->pixelSize()))
            {
                return true;
            }
        }
        return false;
    }

    // Renders one frame that clears the window to a shade of grey. False when the device skipped every
    // attempt (beginFrame).
    [[nodiscard]] bool renderFrame(f32 shade)
    {
        if (!beginFrame())
        {
            return false;
        }
        device->clearBackbuffer(shade, shade, shade);
        device->endFrame();
        return true;
    }
};

} // namespace kay::tests
