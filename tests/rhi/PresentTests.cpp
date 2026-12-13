// SPDX-License-Identifier: MIT
// Presentation tests. They open a window with SDL's "offscreen" video driver, which needs no display: SDL
// creates the surface through VK_EXT_headless_surface. To run them against a real window instead, set
// SDL_VIDEO_DRIVER (wayland, x11), which takes precedence over the driver the tests ask for.
#include <optional>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Platform;
using kay::platform::PlatformDesc;
using kay::platform::Window;
using kay::platform::WindowDesc;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;

constexpr u32 kWindowWidth = 320;
constexpr u32 kWindowHeight = 240;

// Platform, window and device of one test. Members are destroyed in reverse order: device, window, platform.
struct PresentFixture
{
    std::optional<Platform> platform;
    std::optional<Window> window;
    std::optional<Device> device;
    Input input;

    [[nodiscard]] bool create(bool vsync)
    {
        PlatformDesc platformDesc;
        platformDesc.appName = "kay-tests";
        platformDesc.videoDriver = "offscreen";
        platform = Platform::create(platformDesc);
        if (!platform)
        {
            return false;
        }

        WindowDesc windowDesc;
        windowDesc.title = "kay-tests";
        windowDesc.width = kWindowWidth;
        windowDesc.height = kWindowHeight;
        window = Window::create(*platform, windowDesc);
        if (!window)
        {
            return false;
        }

        DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        deviceDesc.window = &*window;
        deviceDesc.vsync = vsync;
        device = Device::create(deviceDesc);
        return device.has_value();
    }

    // Processes window events, then renders one frame. False when the device skipped the frame.
    [[nodiscard]] bool renderFrame(f32 shade)
    {
        platform->pumpEvents(*window, input);
        if (!device->beginFrame(window->pixelSize()))
        {
            return false;
        }
        device->clearBackbuffer(shade, shade, shade);
        device->endFrame();
        return true;
    }
};

} // namespace

TEST_CASE("rhi::Device presents frames to a window")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    // No swapchain before the first frame.
    CHECK(fixture.device->backbufferSize().width == 0u);

    // More frames than frame slots and swapchain images, so that every slot and image is reused.
    for (int frame = 0; frame < 12; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.1f * static_cast<f32>(frame % 10)));
    }
    fixture.device->waitIdle();

    const Extent2D size = fixture.device->backbufferSize();
    CHECK(size.width == fixture.window->pixelSize().width);
    CHECK(size.height == fixture.window->pixelSize().height);
    CHECK(fixture.device->validationMessageCount() == 0u);
    CHECK(fixture.device->loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device rebuilds the swapchain when the window is resized")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    REQUIRE(fixture.renderFrame(0.2f));

    constexpr u32 kNewWidth = 400;
    constexpr u32 kNewHeight = 300;
    fixture.window->setSize(kNewWidth, kNewHeight);
    // The new pixel size arrives as an event, which renderFrame pumps before drawing. With SDL's offscreen
    // driver it comes at once; a real window manager, such as KWin under X11, may take several frames. The
    // limit is about two seconds at 144 Hz.
    constexpr int kMaxFrames = 300;
    for (int frame = 0; frame < kMaxFrames && fixture.device->backbufferSize().width != kNewWidth; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.4f));
    }
    fixture.device->waitIdle();

    CHECK(fixture.window->pixelSize().width == kNewWidth);
    CHECK(fixture.window->pixelSize().height == kNewHeight);
    CHECK(fixture.device->backbufferSize().width == kNewWidth);
    CHECK(fixture.device->backbufferSize().height == kNewHeight);
    CHECK(fixture.device->validationMessageCount() == 0u);
    CHECK(fixture.device->loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device skips frames while the drawable size is zero")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    REQUIRE(fixture.renderFrame(0.3f));

    // A minimized window reports zero pixels on some systems.
    CHECK_FALSE(fixture.device->beginFrame(Extent2D{0, 0}));
    CHECK_FALSE(fixture.device->beginFrame(Extent2D{kWindowWidth, 0}));
    // Drawing resumes as soon as the size is back.
    CHECK(fixture.renderFrame(0.3f));
    fixture.device->waitIdle();
    CHECK(fixture.device->validationMessageCount() == 0u);
    CHECK(fixture.device->loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device presents without vsync")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    for (int frame = 0; frame < 6; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.5f));
    }
    fixture.device->waitIdle();
    CHECK(fixture.device->validationMessageCount() == 0u);
    CHECK(fixture.device->loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device with a window works after a headless device without validation")
{
    // Regression test. vk-bootstrap reuses the surface and debug-messenger entry points of the first instance
    // in the process (see Device.cpp), so this order used to crash. ctest also runs this case in a process of
    // its own, where the headless device below really is the first instance.
    {
        DeviceDesc headlessDesc;
        headlessDesc.applicationName = "kay-tests";
        headlessDesc.enableValidation = false;
        const std::optional<Device> headless = Device::create(headlessDesc);
        REQUIRE(headless.has_value());
    }

    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    REQUIRE(fixture.renderFrame(0.6f));
    fixture.device->waitIdle();
    CHECK(fixture.device->validationMessageCount() == 0u);
    CHECK(fixture.device->loaderMessageCount() == 0u);
}
