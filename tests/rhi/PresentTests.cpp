// SPDX-License-Identifier: MIT
// Presentation tests, with the window of PresentFixture.h.
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "PresentFixture.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::platform::Extent2D;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::PresentMode;
using kay::tests::kWindowWidth;
using kay::tests::PresentFixture;

// The present mode of the current swapchain by name, "none" without a swapchain: a string doctest can print.
[[nodiscard]] std::string presentModeName(const Device& device)
{
    const std::optional<PresentMode> mode = device.presentMode();
    return mode ? std::string(toString(*mode)) : std::string("none");
}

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
    // two sizes can arrive in either order: under X11 the Vulkan surface may report the new size, and the
    // swapchain follow it, frames before SDL delivers the event (seen with RADV on the Radeon 610M). The
    // limit is about two seconds at 144 Hz.
    constexpr int kMaxFrames = 300;
    const auto resized = [&fixture]
    {
        return fixture.device->backbufferSize().width == kNewWidth &&
               fixture.window->pixelSize().width == kNewWidth;
    };
    for (int frame = 0; frame < kMaxFrames && !resized(); ++frame)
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

TEST_CASE("rhi::Device turns vsync off and on between frames")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    Device& device = *fixture.device;
    CHECK(device.isVsyncEnabled());
    // No swapchain before the first frame.
    CHECK(presentModeName(device) == "none");
    REQUIRE(fixture.renderFrame(0.1f));
    CHECK(presentModeName(device) == "fifo");

    // The new present mode comes with the swapchain of the next frame.
    device.setVsync(false);
    CHECK_FALSE(device.isVsyncEnabled());
    CHECK(presentModeName(device) == "fifo");
    REQUIRE(fixture.renderFrame(0.2f));
    // Mailbox, otherwise immediate, otherwise FIFO: it depends on the window system.
    const std::string withoutVsync = presentModeName(device);
    MESSAGE("present mode without vsync: " << withoutVsync);
    CHECK(withoutVsync != "none");
    CHECK(withoutVsync != "fifo relaxed");

    // Again the same value: nothing changes.
    device.setVsync(false);
    REQUIRE(fixture.renderFrame(0.3f));
    CHECK(presentModeName(device) == withoutVsync);

    device.setVsync(true);
    CHECK(device.isVsyncEnabled());
    for (int frame = 0; frame < 4; ++frame)
    {
        CAPTURE(frame);
        REQUIRE(fixture.renderFrame(0.4f));
    }
    CHECK(presentModeName(device) == "fifo");
    device.waitIdle();
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device: setFrameRateLimit keeps a valid limit, or none")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(false));
    Device& device = *fixture.device;
    CHECK(device.frameRateLimit() == 0.0); // DeviceDesc::frameRateLimit: none by default

    device.setFrameRateLimit(144.0);
    CHECK(device.frameRateLimit() == 144.0);
    device.setFrameRateLimit(0.5); // below 1 frame per second: 1
    CHECK(device.frameRateLimit() == 1.0);
    device.setFrameRateLimit(-30.0);
    CHECK(device.frameRateLimit() == 0.0);
    device.setFrameRateLimit(60.0);
    device.setFrameRateLimit(std::numeric_limits<f64>::quiet_NaN());
    CHECK(device.frameRateLimit() == 0.0);
}

TEST_CASE("rhi::Device: the frame-rate limit spaces the frames and its wait is not CPU time")
{
    // 100 frames per second: a frame may begin 10 ms after the previous one at the earliest, so 21 frames
    // span at least 20 intervals.
    constexpr f64 kLimit = 100.0;
    constexpr f64 kIntervalSeconds = 1.0 / kLimit;
    constexpr int kFrames = 21;

    PresentFixture fixture;
    REQUIRE(fixture.create(false)); // without vsync nothing else paces the frames
    Device& device = *fixture.device;
    device.setFrameRateLimit(kLimit);
    CHECK(device.frameRateLimit() == kLimit);

    // Either beginFrame waits by itself, or the program waits before reading its input: then a second call
    // returns at once, and beginFrame does not wait again.
    bool waitFirst = false;
    SUBCASE("beginFrame waits")
    {
        waitFirst = false;
    }
    SUBCASE("the program waits first, once per frame")
    {
        waitFirst = true;
    }

    const kay::Stopwatch stopwatch;
    for (int frame = 0; frame < kFrames; ++frame)
    {
        CAPTURE(frame);
        if (waitFirst)
        {
            device.waitForNextFrame();
            const kay::Stopwatch again;
            device.waitForNextFrame();
            CHECK(again.elapsedSeconds() < kIntervalSeconds / 2.0);
        }
        REQUIRE(fixture.renderFrame(0.5f));
    }
    const f64 elapsed = stopwatch.elapsedSeconds();
    MESSAGE(kFrames << " frames at most " << kLimit << " per second took " << elapsed << " s");
    CHECK(elapsed >= (kFrames - 1) * kIntervalSeconds);
    // Waiting twice per frame would take twice as long.
    CHECK(elapsed < 1.75 * (kFrames - 1) * kIntervalSeconds);

    // Most of each interval is spent waiting; were the wait CPU time, a frame would take the whole interval.
    const kay::rhi::FrameTimings& timings = device.frameTimings();
    CHECK(timings.frameNumber > 0u);
    MESSAGE("CPU time of frame " << timings.frameNumber << ": " << timings.cpuMilliseconds << " ms");
    CHECK(timings.cpuMilliseconds < 0.6 * kIntervalSeconds * 1000.0);

    device.setFrameRateLimit(0.0);
    CHECK(device.frameRateLimit() == 0.0);
    REQUIRE(fixture.renderFrame(0.5f));
    device.waitIdle();
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device: the low latency waits for the screen")
{
    PresentFixture fixture;
    REQUIRE(fixture.create(true));
    Device& device = *fixture.device;
    CHECK_FALSE(device.lowLatency());
    device.setLowLatency(true);
    CHECK(device.lowLatency());

    // Enough frames for the wait to go from the frame before the last to the last, and for a new swapchain in
    // between, which starts without frames to wait for.
    u32 seen = 0;
    f64 longest = 0.0;
    for (int frame = 0; frame < 90; ++frame)
    {
        CAPTURE(frame);
        if (frame == 60)
        {
            device.setVsync(false); // no wait
        }
        else if (frame == 70)
        {
            device.setVsync(true);
        }
        device.waitForNextFrame();
        device.waitForNextFrame(); // only once per frame
        REQUIRE(fixture.renderFrame(0.5f));
        const kay::rhi::FrameTimings& timings = device.frameTimings();
        if (timings.latencyAvailable)
        {
            ++seen;
            longest = std::max(longest, timings.latencyMilliseconds);
            CHECK(timings.latencyMilliseconds > 0.0);
        }
    }
    MESSAGE("present wait: ", device.presentWaitSupported(), ", frames seen: ", seen,
            ", longest latency: ", longest, " ms");
    // Without the extensions the loop goes on as before, and says nothing of the screen.
    CHECK((seen > 0) == device.presentWaitSupported());
    device.waitIdle();
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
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
