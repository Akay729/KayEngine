// SPDX-License-Identifier: MIT
// platform::Process. The program is CMake in command mode (cmake -E): it is there wherever the engine builds,
// on every system, and it can print, fail, wait and copy a file to its output.
#include <chrono>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Process.h"

#ifndef KAY_CMAKE_COMMAND
#    error "KAY_CMAKE_COMMAND must name the cmake program (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f64;
using kay::usize;
using kay::platform::Process;

// The longest a program that should end at once may take: generous, for slow machines and the sanitizers.
constexpr f64 kEndTimeoutSeconds = 30.0;

[[nodiscard]] std::optional<Process> startCmake(std::vector<std::string> arguments)
{
    arguments.insert(arguments.begin(), KAY_CMAKE_COMMAND);
    return Process::start(arguments);
}

// Polls the way a frame loop does, about once per millisecond, until the program ends; false when it has not
// ended after kEndTimeoutSeconds.
[[nodiscard]] bool pollUntilEnded(Process& process)
{
    const kay::Stopwatch stopwatch;
    while (!process.poll())
    {
        if (stopwatch.elapsedSeconds() > kEndTimeoutSeconds)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// A file of `size` letters, without line breaks: no system changes them on the way through a pipe.
void writeLetters(const std::filesystem::path& path, usize size)
{
    const std::string letters(size, 'k');
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(letters))));
}

} // namespace

TEST_CASE("platform::Process: runs a program and collects its output")
{
    std::optional<Process> process = startCmake({"-E", "echo", "hello from a process"});
    REQUIRE(process.has_value());
    REQUIRE(pollUntilEnded(*process));
    CHECK(process->hasEnded());
    CHECK(process->exitCode() == 0);
    // The line ends with "\n", or "\r\n" on Windows.
    CHECK(process->output().starts_with("hello from a process"));
    CHECK(process->poll()); // an ended program stays ended
}

TEST_CASE("platform::Process: a failing program gives its exit code and its standard error")
{
    // cmake -E cat with a missing file writes the error to standard error and exits with 1.
    std::optional<Process> process = startCmake({"-E", "cat", "kay-tests-no-such-file"});
    REQUIRE(process.has_value());
    process->wait();
    CHECK(process->hasEnded());
    CHECK(process->exitCode() == 1);
    CHECK(process->output().find("kay-tests-no-such-file") != std::string::npos);
}

TEST_CASE("platform::Process: a program that does not exist does not start")
{
    const kay::tests::ExpectedErrors expectedErrors;
    const std::vector<std::string> arguments = {"/kay-tests/no-such-program"};
    CHECK_FALSE(Process::start(arguments).has_value());
}

TEST_CASE("platform::Process: output larger than a pipe is read while the program runs")
{
    const kay::tests::ScratchDirectory scratch("kay-process-tests");
    const std::filesystem::path path = scratch.path() / "letters.txt";

    SUBCASE("1 MiB is kept whole")
    {
        // Far more than a pipe holds (64 KiB on Linux): the program ends only if its output is read
        // meanwhile.
        constexpr usize kSize = 1024 * 1024;
        writeLetters(path, kSize);
        std::optional<Process> process = startCmake({"-E", "cat", kay::toUtf8String(path)});
        REQUIRE(process.has_value());
        REQUIRE(pollUntilEnded(*process));
        CHECK(process->exitCode() == 0);
        CHECK(process->output().size() == kSize);
    }

    SUBCASE("beyond kMaxOutputBytes the output is cut, with a note")
    {
        constexpr usize kSize = Process::kMaxOutputBytes + 100 * 1024;
        writeLetters(path, kSize);
        std::optional<Process> process = startCmake({"-E", "cat", kay::toUtf8String(path)});
        REQUIRE(process.has_value());
        process->wait(); // the rest is still read, so the program ends
        CHECK(process->exitCode() == 0);
        const std::string& output = process->output();
        CHECK(output.size() > Process::kMaxOutputBytes);
        CHECK(output.size() < kSize);
        CHECK(output.find_first_not_of('k') == Process::kMaxOutputBytes);
        CHECK(output.ends_with("[output truncated]\n"));
    }
}

TEST_CASE("platform::Process: destroying a program that still runs stops it")
{
    const kay::Stopwatch stopwatch;
    {
        std::optional<Process> process = startCmake({"-E", "sleep", "60"});
        REQUIRE(process.has_value());
        CHECK_FALSE(process->poll());
        CHECK_FALSE(process->hasEnded());
    }
    // Asked to end, cmake does so at once: long before its 60 seconds, and before it would have been forced.
    CHECK(stopwatch.elapsedSeconds() < Process::kStopTimeoutSeconds);
}

TEST_CASE("platform::Process: a moved process keeps the program")
{
    std::optional<Process> process = startCmake({"-E", "echo", "moved"});
    REQUIRE(process.has_value());
    Process moved = std::move(*process);
    process.reset(); // the moved-from object owns nothing: destroying it leaves the program alone
    moved.wait();
    CHECK(moved.exitCode() == 0);
    CHECK(moved.output().starts_with("moved"));
}
