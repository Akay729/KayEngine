// SPDX-License-Identifier: MIT
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include <doctest/doctest.h>

#include "kay/core/Environment.h"
#include "kay/platform/Platform.h"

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
    std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(desc);
    REQUIRE(platform.has_value());

    const std::optional<std::filesystem::path> path = platform->userDataPath();
    REQUIRE(path.has_value());
    std::error_code error;
    CHECK(std::filesystem::is_directory(*path, error));
    CHECK(std::filesystem::equivalent(
        *path, std::filesystem::path(*dataHome) / "KayEngine Tests" / "User Data", error));
    CHECK_FALSE(error);
}
