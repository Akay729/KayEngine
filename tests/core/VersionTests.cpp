// SPDX-License-Identifier: MIT
// Tests for kay/core/Version.h: the version comes from project(), the commit has the documented form.

#include <format>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "kay/core/Version.h"

#ifndef KAY_TEST_PROJECT_VERSION
#    error "KAY_TEST_PROJECT_VERSION is defined by tests/CMakeLists.txt"
#endif

TEST_CASE("kay::versionString: the version of project() in CMakeLists.txt")
{
    const kay::Version version = kay::engineVersion();
    CHECK(kay::versionString() == std::string_view(KAY_TEST_PROJECT_VERSION));
    CHECK(std::format("{}.{}.{}", version.major, version.minor, version.patch) == kay::versionString());
}

TEST_CASE("kay::buildCommit: hexadecimal digits, maybe followed by -dirty, or unknown")
{
    std::string_view commit = kay::buildCommit();
    MESSAGE("build commit: " << std::string(commit));
    if (commit == "unknown")
    {
        return; // sources without git, such as an archive
    }
    if (commit.ends_with("-dirty"))
    {
        commit.remove_suffix(std::string_view("-dirty").size());
    }
    // git uses more than 7 digits when 7 name more than one object.
    CHECK(commit.size() >= 7);
    CHECK(commit.size() <= 40);
    CHECK(commit.find_first_not_of("0123456789abcdef") == std::string_view::npos);
}
