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

    // Processes window events, then starts a frame. False when the device skipped the frame.
    [[nodiscard]] bool beginFrame()
    {
        platform->pumpEvents(*window, input);
        return device->beginFrame(window->pixelSize());
    }

    // Renders one frame that clears the window to a shade of grey. False when the device skipped the frame.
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
