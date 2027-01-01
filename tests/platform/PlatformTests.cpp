// SPDX-License-Identifier: MIT
#include <cmath>
#include <csignal>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include <doctest/doctest.h>

#include "kay/core/Environment.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"

TEST_CASE("platform::Window: size in window coordinates, and text input that starts off")
{
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen"; // SDL_VIDEO_DRIVER takes precedence, as in the other window tests
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());
    kay::platform::WindowDesc windowDesc;
    windowDesc.title = "kay-tests";
    windowDesc.width = 320;
    windowDesc.height = 240;
    std::optional<kay::platform::Window> window = kay::platform::Window::create(*platform, windowDesc);
    REQUIRE(window.has_value());

    const kay::platform::Extent2D size = window->size();
    const kay::platform::Extent2D pixels = window->pixelSize();
    CHECK(size.width > 0u);
    CHECK(size.height > 0u);
    // On a HiDPI display a window has more pixels than window coordinates, never fewer.
    CHECK(pixels.width >= size.width);
    CHECK(pixels.height >= size.height);
    if (platform->videoDriver() == "offscreen")
    {
        CHECK(size == kay::platform::Extent2D{320, 240});
        CHECK(pixels == size);
    }

    CHECK_FALSE(window->isTextInputEnabled());
    CHECK(window->setTextInput(true));
    CHECK(window->isTextInputEnabled());
    CHECK(window->setTextInput(true)); // the same state again: nothing to do
    CHECK(window->setTextInput(false));
    CHECK_FALSE(window->isTextInputEnabled());
}

TEST_CASE("platform::Window: displayRefreshRate is a rate in Hz or 0")
{
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen";
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());
    kay::platform::WindowDesc windowDesc;
    windowDesc.title = "kay-tests";
    windowDesc.width = 320;
    windowDesc.height = 240;
    std::optional<kay::platform::Window> window = kay::platform::Window::create(*platform, windowDesc);
    REQUIRE(window.has_value());

    // The value depends on the display, and on the video driver: SDL's offscreen driver may not know one.
    const kay::f32 rate = window->displayRefreshRate();
    MESSAGE("display refresh rate with the " << platform->videoDriver() << " driver: " << rate << " Hz");
    CHECK(std::isfinite(rate));
    CHECK(rate >= 0.0f);
    CHECK(rate < 1000.0f);
}

TEST_CASE("platform::Window: the window opened last has the keyboard")
{
    kay::platform::PlatformDesc desc;
    desc.appName = "kay-tests";
    desc.videoDriver = "offscreen";
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());
    std::optional<kay::platform::Window> window = kay::platform::Window::create(*platform, {});
    REQUIRE(window.has_value());
    CHECK(window->hasFocus());
    const std::optional<kay::platform::Window> other = kay::platform::Window::create(*platform, {});
    REQUIRE(other.has_value());
    CHECK(other->hasFocus());
    CHECK_FALSE(window->hasFocus());
}

TEST_CASE("platform::Platform: a request to end closes the window, or ends the program at once")
{
    // Without the handlers of doctest, as in a program: SDL leaves alone a signal that has one.
    struct DefaultHandlers
    {
        void (*interrupt)(int) = std::signal(SIGINT, SIG_DFL);
        void (*terminate)(int) = std::signal(SIGTERM, SIG_DFL);
        ~DefaultHandlers()
        {
            std::signal(SIGINT, interrupt);
            std::signal(SIGTERM, terminate);
        }
    };
    const DefaultHandlers handlers;
    kay::platform::PlatformDesc desc;
    desc.videoDriver = "offscreen";
    const auto hasHandler = [](int signal)
    {
        void (*const handler)(int) = std::signal(signal, SIG_DFL);
        std::signal(signal, handler);
        return handler != SIG_DFL;
    };

    SUBCASE("a window that closes")
    {
        std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
        REQUIRE(platform.has_value());
        std::optional<kay::platform::Window> window = kay::platform::Window::create(*platform, {});
        REQUIRE(window.has_value());
        REQUIRE(hasHandler(SIGTERM)); // or this ends the tests
        CHECK(hasHandler(SIGINT));
        CHECK(std::raise(SIGTERM) == 0);
        kay::platform::Input input;
        platform->pumpEvents(*window, input);
        CHECK(window->shouldClose());
    }
    SUBCASE("a program without events")
    {
        desc.endsThroughEvents = false;
        const std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
        REQUIRE(platform.has_value());
        CHECK_FALSE(hasHandler(SIGTERM));
        CHECK_FALSE(hasHandler(SIGINT));
    }
}

// Run by the kay-tests-user-data-path entry of ctest, which points XDG_DATA_HOME into the build folder so
// that the test does not write into the home folder. SDL follows XDG_DATA_HOME on Linux only.
TEST_CASE("platform::Platform: userDataPath is a folder under XDG_DATA_HOME" * doctest::skip())
{
    const std::optional<std::string> dataHome = kay::environmentVariable("XDG_DATA_HOME");
    REQUIRE(dataHome.has_value());

    kay::platform::PlatformDesc desc;
    desc.organization = "KayEngine Tests";
    desc.appName = "User Data";
    desc.videoDriver = "offscreen";
    const std::filesystem::path expected = std::filesystem::path(*dataHome) / "KayEngine Tests" / "User Data";

    // Before create(): the folder for a log file opened first.
    const std::optional<std::filesystem::path> early = kay::platform::Platform::userDataPath(desc);
    REQUIRE(early.has_value());
    std::error_code error;
    CHECK(std::filesystem::is_directory(*early, error));
    CHECK(std::filesystem::equivalent(*early, expected, error));
    CHECK_FALSE(error);

    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());

    const std::optional<std::filesystem::path> path = platform->userDataPath();
    REQUIRE(path.has_value());
    CHECK(std::filesystem::is_directory(*path, error));
    CHECK(std::filesystem::equivalent(*path, expected, error));
    CHECK_FALSE(error);
}
