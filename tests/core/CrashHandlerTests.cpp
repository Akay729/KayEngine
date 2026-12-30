// SPDX-License-Identifier: MIT
// Tests for kay::CrashHandler: what a process that crashes leaves in its log. The crashes happen in another
// process: this program again, with only the case "CrashHandler: crashes on purpose".

#include <array>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/Assert.h"
#include "kay/core/Config.h"
#include "kay/core/CrashHandler.h"
#include "kay/core/Environment.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/LogFile.h"
#include "kay/core/Types.h"
#include "kay/platform/Process.h"

#if defined(KAY_PLATFORM_LINUX)
#    include <pthread.h>
#    include <sys/prctl.h>
#    include <unistd.h>

namespace
{

using kay::CrashHandler;
using kay::usize;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

// How the child process is told what to do.
constexpr const char* kCrashVariable = "KAY_TEST_CRASH";
constexpr const char* kLogVariable = "KAY_TEST_CRASH_LOG";

// The functions that crash, never inlined, so that the trace names them. What the compiler could see through
// is volatile, so that the mistakes stay in the program as they are written.
[[gnu::noinline]] void writeThroughNullPointer()
{
    int* volatile nowhere = nullptr;
    *nowhere = 1;
}

[[gnu::noinline]] void callNullFunction()
{
    void (*volatile function)() = nullptr;
    function();
    volatile int afterTheCall = 0; // a call and not a jump
    static_cast<void>(afterTheCall);
}

[[gnu::noinline]] int overflowTheStack(int depth)
{
    std::array<volatile char, 4096> page;
    page[0] = static_cast<char>(depth);
    const int deeper = depth >= 0 ? overflowTheStack(depth + 1) : 0;
    return deeper + page[0];
}

[[gnu::noinline]] void abortOnPurpose()
{
    std::abort();
}

[[gnu::noinline]] void panicOnPurpose()
{
    kay::panic("the reason of the panic is {}", 42);
}

struct CrashResult
{
    int exitCode = 0;
    std::string log;    // the child's log file
    std::string output; // the child's stderr and stdout
};

// Runs the crash called `name` in another process.
[[nodiscard]] CrashResult crashInAnotherProcess(const char* name)
{
    const ScratchDirectory scratch("kay-crash-tests");
    const std::filesystem::path log = scratch.path() / "crash.log";
    std::error_code error;
    const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe", error);
    REQUIRE_FALSE(error);

    // Through env, which becomes the program it starts, so the signal that ends it is seen here. SDL reads
    // the environment of this process only once: setenv would reach the first child alone.
    // A sanitizer would answer the signals itself and end the process its own way: it leaves them alone.
    const std::array<std::string, 8> arguments{"/usr/bin/env",
                                               "TSAN_OPTIONS=handle_segv=0:handle_sigbus=0",
                                               "ASAN_OPTIONS=handle_segv=0:handle_sigbus=0",
                                               std::format("{}={}", kCrashVariable, name),
                                               std::format("{}={}", kLogVariable, log.string()),
                                               program.string(),
                                               "--no-skip",
                                               "--test-case=CrashHandler: crashes on purpose"};
    std::optional<kay::platform::Process> process = kay::platform::Process::start(arguments);
    REQUIRE(process.has_value());
    process->wait();

    const std::optional<std::string> text = kay::readTextFile(log);
    REQUIRE(text.has_value());
    return {process->exitCode(), *text, process->output()};
}

[[nodiscard]] bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// The line of call `index` in the first trace of `log`.
[[nodiscard]] std::string callLine(std::string_view log, usize index)
{
    const usize start = log.find("    #" + std::to_string(index) + " ");
    return start == std::string_view::npos ? std::string{}
                                           : std::string(log.substr(start, log.find('\n', start) - start));
}

} // namespace

TEST_CASE("CrashHandler: crashes on purpose" * doctest::skip())
{
    const std::optional<std::string> crash = kay::environmentVariable(kCrashVariable);
    const std::optional<std::string> log = kay::environmentVariable(kLogVariable);
    if (!crash || !log)
    {
        return; // run by hand, not by the tests below
    }
    ::prctl(PR_SET_DUMPABLE, 0); // no core dump for a crash that is expected
    const std::optional<kay::LogFile> logFile = kay::LogFile::open(*log);
    REQUIRE(logFile.has_value());
    const std::optional<CrashHandler> crashHandler = CrashHandler::install(logFile->path());
    REQUIRE(crashHandler.has_value());
    kay::logWarn("The last message before the crash");

    if (*crash == "null pointer")
    {
        writeThroughNullPointer();
    }
    else if (*crash == "null function")
    {
        callNullFunction();
    }
    else if (*crash == "stack overflow")
    {
        static_cast<void>(overflowTheStack(0));
    }
    else if (*crash == "abort")
    {
        abortOnPurpose();
    }
    else if (*crash == "panic")
    {
        panicOnPurpose();
    }
    else if (*crash == "thread")
    {
        std::thread(
            []
            {
                ::pthread_setname_np(::pthread_self(), "crash-thread");
                writeThroughNullPointer();
            })
            .join();
    }
    else if (*crash == "sent")
    {
        ::kill(::getpid(), SIGBUS);
    }
    FAIL("still running after the crash: " << *crash);
}

TEST_CASE("CrashHandler: an invalid memory access leaves its call stack in the log")
{
    const CrashResult crash = crashInAnotherProcess("null pointer");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGSEGV); // the process ends as it would have
    // The report comes after the log's own lines.
    const usize message = crash.log.find("The last message before the crash\n");
    const usize report = crash.log.find("\nCrash: SIGSEGV (invalid memory access) at the address 0x0, in the "
                                        "thread kay-tests\nCall stack, from the innermost call");
    REQUIRE(message != std::string::npos);
    REQUIRE(report != std::string::npos);
    CHECK(message < report);
    CHECK(crash.log.find("Crash:", report + 2) == std::string::npos);
    CHECK(contains(callLine(crash.log, 0), "writeThroughNullPointer"));
    CHECK(contains(callLine(crash.log, 0), "[kay-tests+0x"));
    CHECK(contains(crash.log, " main [kay-tests+0x"));
    CHECK(contains(crash.log, "    addr2line -Cfipe '/"));
    // The same on stderr.
    CHECK(contains(crash.output, "Crash: SIGSEGV (invalid memory access) at the address 0x0"));
    CHECK(contains(crash.output, callLine(crash.log, 0)));
}

TEST_CASE("CrashHandler: a call through a null function pointer names the caller")
{
    const CrashResult crash = crashInAnotherProcess("null function");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGSEGV);
    CHECK(callLine(crash.log, 0) == "    #0  ? [0x0]");
    CHECK(contains(callLine(crash.log, 1), "callNullFunction"));
}

TEST_CASE("CrashHandler: a stack overflow is reported")
{
    const CrashResult crash = crashInAnotherProcess("stack overflow");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGSEGV);
    CHECK(contains(crash.log, "Crash: SIGSEGV"));
    CHECK(contains(callLine(crash.log, 1), "overflowTheStack"));
}

TEST_CASE("CrashHandler: abort is reported with who called it")
{
    const CrashResult crash = crashInAnotherProcess("abort");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGABRT);
    CHECK(contains(crash.log, "Crash: SIGABRT (abort), in the thread kay-tests\n"));
    CHECK(contains(crash.log, "abortOnPurpose"));
}

TEST_CASE("CrashHandler: a panic is in the log once, with its calls")
{
    const CrashResult crash = crashInAnotherProcess("panic");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGABRT);
    CHECK(contains(crash.log, "[fatal] the reason of the panic is 42\n"));
    CHECK(contains(crash.log, "[fatal] Call stack, from the innermost call:\n"));
    CHECK(contains(crash.log, "(anonymous namespace)::panicOnPurpose()")); // a readable name
    CHECK_FALSE(contains(crash.log, "Crash:"));
}

TEST_CASE("CrashHandler: the report names the thread that crashed")
{
    const CrashResult crash = crashInAnotherProcess("thread");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGSEGV);
    CHECK(contains(crash.log, "in the thread crash-thread\n"));
    CHECK(contains(callLine(crash.log, 0), "writeThroughNullPointer"));
}

TEST_CASE("CrashHandler: a signal sent by a program ends the process too")
{
    const CrashResult crash = crashInAnotherProcess("sent");
    CAPTURE(crash.log);
    CHECK(crash.exitCode == -SIGBUS);
    CHECK(contains(crash.log, "Crash: SIGBUS (memory that cannot be read or written), in the thread"));
}

TEST_CASE("CrashHandler: one at a time, and it puts back what was there")
{
    struct sigaction before{};
    REQUIRE(::sigaction(SIGSEGV, nullptr, &before) == 0);
    const auto handlesAsBefore = [&before]
    {
        struct sigaction now{};
        REQUIRE(::sigaction(SIGSEGV, nullptr, &now) == 0);
        return now.sa_handler == before.sa_handler && now.sa_flags == before.sa_flags;
    };
    {
        std::optional<CrashHandler> first = CrashHandler::install();
        REQUIRE(first.has_value());
        CHECK_FALSE(handlesAsBefore());
        {
            const ExpectedErrors expected;
            CHECK_FALSE(CrashHandler::install().has_value());
        }
        CHECK_FALSE(handlesAsBefore()); // the refused one has not touched the first

        const CrashHandler moved = std::move(*first);
        first.reset();
        CHECK_FALSE(handlesAsBefore());
    }
    CHECK(handlesAsBefore());

    // The log file must exist: a LogFile has made it.
    const ScratchDirectory scratch;
    {
        const ExpectedErrors expected;
        CHECK_FALSE(CrashHandler::install(scratch.path() / "missing.log").has_value());
    }
    CHECK(handlesAsBefore());
    CHECK(CrashHandler::install().has_value());
}

#endif
