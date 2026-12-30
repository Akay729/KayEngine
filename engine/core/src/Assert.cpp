// SPDX-License-Identifier: MIT
#include "kay/core/Assert.h"

#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "kay/core/Log.h"
#include "kay/core/StackTrace.h"
#include "kay/core/Types.h"

#if defined(KAY_PLATFORM_WINDOWS)
#    if !defined(WIN32_LEAN_AND_MEAN)
#        define WIN32_LEAN_AND_MEAN
#    endif
#    if !defined(NOMINMAX)
#        define NOMINMAX
#    endif
#    include <windows.h>
#    if defined(_MSC_VER)
#        include <intrin.h>
#    endif
#else
#    include <charconv>
#    include <csignal>
#    include <fstream>
#    include <system_error>
#endif

namespace kay
{
namespace detail
{
// Defined in Log.cpp: logs without applying the level filter. Not declared in Log.h on purpose, because only
// fatal errors may bypass the filter.
void logUnfiltered(LogLevel level, std::string_view message);
// Defined in CrashHandler.cpp: the abort() that ends a fatal error is not reported as a crash too.
void skipAbortReport();
} // namespace detail

bool isDebuggerAttached()
{
#if defined(KAY_PLATFORM_WINDOWS)
    return IsDebuggerPresent() != 0;
#else
    // A tracer (gdb, lldb, strace, ...) shows up as a non-zero "TracerPid:" line in /proc/self/status.
    constexpr std::string_view kTracerKey = "TracerPid:";
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line))
    {
        std::string_view value(line);
        if (!value.starts_with(kTracerKey))
        {
            continue;
        }
        value.remove_prefix(kTracerKey.size());
        const usize digits = value.find_first_not_of(" \t");
        if (digits == std::string_view::npos)
        {
            return false;
        }
        value.remove_prefix(digits);
        const char* const first = value.data();
        i64 tracerPid = 0;
        const std::from_chars_result parsed = std::from_chars(first, first + value.size(), tracerPid);
        return parsed.ec == std::errc{} && tracerPid != 0;
    }
    return false;
#endif
}

void debugBreak()
{
#if defined(KAY_PLATFORM_WINDOWS)
#    if defined(_MSC_VER)
    __debugbreak(); // MSVC and clang-cl
#    else
    DebugBreak(); // MinGW
#    endif
#else
    std::raise(SIGTRAP);
#endif
}

void fatalError(std::string_view message)
{
    detail::logUnfiltered(LogLevel::Fatal, message);
    // A message of its own, after the first: whatever happens while the names are read, the reason is safe.
    const std::string calls = StackTrace::capture().toString();
    if (!calls.empty())
    {
        detail::logUnfiltered(LogLevel::Fatal, "Call stack, from the innermost call:\n" + calls);
    }
    if (isDebuggerAttached())
    {
        debugBreak();
    }
    detail::skipAbortReport();
    std::abort();
}

namespace detail
{
void assertFailed(const char* expression, const char* file, int line, std::string_view message)
{
    if (message.empty())
    {
        fatalError(std::format("Assertion failed: {} ({}:{})", expression, file, line));
    }
    fatalError(std::format("Assertion failed: {} ({}:{}): {}", expression, file, line, message));
}
} // namespace detail
} // namespace kay
