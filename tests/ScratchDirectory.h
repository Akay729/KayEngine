// SPDX-License-Identifier: MIT
// A new folder under the system's temporary folder, deleted with its contents when the test ends: for tests
// that write files.
#pragma once

#include <filesystem>
#include <format>
#include <string_view>
#include <system_error>

#include <doctest/doctest.h>

#include "kay/core/Time.h"

namespace kay::tests
{

class ScratchDirectory
{
public:
    // The folder's name is `prefix` followed by the time, so that no two tests share one.
    explicit ScratchDirectory(std::string_view prefix = "kay-tests")
    {
        std::error_code error;
        const std::filesystem::path tempRoot = std::filesystem::temp_directory_path(error);
        REQUIRE_FALSE(error);
        m_path = tempRoot / std::format("{}-{}", prefix, monotonicNanoseconds());
        // Fails when the path exists: never use, and later delete, a directory this test did not create.
        REQUIRE(std::filesystem::create_directory(m_path, error));
    }
    ~ScratchDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(m_path, error);
    }
    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return m_path; }

private:
    std::filesystem::path m_path;
};

} // namespace kay::tests
