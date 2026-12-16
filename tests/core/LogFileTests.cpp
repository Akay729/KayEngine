// SPDX-License-Identifier: MIT
// Tests for kay::LogFile: the messages reach the file, the previous file is kept as ".old", and failures.

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/LogFile.h"

namespace
{

using kay::LogFile;
using kay::tests::ScratchDirectory;

// Keeps the messages these tests log off stderr, at a level that shows them in every build.
class QuietLog : public kay::tests::ScopedLogLevel
{
public:
    QuietLog() : ScopedLogLevel(kay::LogLevel::Info) { kay::setStderrLogging(false); }
    ~QuietLog() { kay::setStderrLogging(true); } // the default: the logger has no getter for this flag
    QuietLog(const QuietLog&) = delete;
    QuietLog& operator=(const QuietLog&) = delete;
};

[[nodiscard]] std::string readText(const std::filesystem::path& path)
{
    const std::optional<std::string> text = kay::readTextFile(path);
    REQUIRE(text.has_value());
    return *text;
}

[[nodiscard]] bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

// Opens `path`, logs `message` and closes it.
void logOneRun(const std::filesystem::path& path, const std::string& message)
{
    const std::optional<LogFile> file = LogFile::open(path);
    REQUIRE(file.has_value());
    kay::logInfo("{}", message);
}

} // namespace

TEST_CASE("kay::LogFile: writes the messages logged while it is open, one line each")
{
    const QuietLog quiet;
    const ScratchDirectory directory("kay-log-file");
    const std::filesystem::path path = directory.path() / "test.log";
    {
        const std::optional<LogFile> file = LogFile::open(path);
        REQUIRE(file.has_value());
        CHECK(file->path() == path);
        kay::logInfo("first message {}", 1);
        kay::logWarn("second message");

        // Every line is flushed at once: the file is complete while it is still open.
        const std::string text = readText(path);
        CHECK(text.starts_with("Log opened on "));
        CHECK(contains(text, " UTC\n"));
        CHECK(contains(text, "] [info ] first message 1\n"));
        CHECK(contains(text, "] [warn ] second message\n"));
        CHECK(std::count(text.begin(), text.end(), '\n') == 3);
    }
    kay::logInfo("after closing");
    CHECK_FALSE(contains(readText(path), "after closing"));
}

TEST_CASE("kay::LogFile: opening a file keeps the previous one as .old")
{
    const QuietLog quiet;
    const ScratchDirectory directory("kay-log-file");
    const std::filesystem::path path = directory.path() / "test.log";
    const std::filesystem::path previous = LogFile::previousPath(path);
    CHECK(previous == directory.path() / "test.log.old");

    logOneRun(path, "first run");
    std::error_code error;
    CHECK_FALSE(std::filesystem::exists(previous, error));

    logOneRun(path, "second run");
    CHECK(contains(readText(path), "second run"));
    CHECK_FALSE(contains(readText(path), "first run"));
    CHECK(contains(readText(previous), "first run"));

    // Only one previous file: the third run replaces the first one's.
    logOneRun(path, "third run");
    CHECK(contains(readText(path), "third run"));
    CHECK(contains(readText(previous), "second run"));
    CHECK_FALSE(contains(readText(previous), "first run"));
}

TEST_CASE("kay::LogFile: a moved log file keeps writing")
{
    const QuietLog quiet;
    const ScratchDirectory directory("kay-log-file");
    const std::filesystem::path path = directory.path() / "test.log";
    std::optional<LogFile> opened = LogFile::open(path);
    REQUIRE(opened.has_value());
    std::optional<LogFile> moved = std::move(*opened);
    opened.reset();
    kay::logInfo("after the move");
    CHECK(moved->path() == path);
    CHECK(contains(readText(path), "after the move"));
    moved.reset();
    kay::logInfo("after closing");
    CHECK_FALSE(contains(readText(path), "after closing"));
}

TEST_CASE("kay::LogFile: a file that cannot be opened fails with a message")
{
    const ScratchDirectory directory("kay-log-file");
    const kay::tests::ExpectedErrors expected;
    CHECK_FALSE(LogFile::open(directory.path() / "missing folder" / "test.log").has_value());
}
