// SPDX-License-Identifier: MIT
#pragma once

#include <format>
#include <string_view>

#include "kay/core/Config.h"

namespace kay
{
/// True when a debugger is attached to the process.
[[nodiscard]] bool isDebuggerAttached();

/// Stops in the attached debugger. Without a debugger the process is usually terminated.
void debugBreak();

/// Reports an unrecoverable error: logs `message` and the calls that led here (StackTrace) at Fatal level,
/// ignoring the level filter, stops in the debugger if one is attached, then calls std::abort().
[[noreturn]] void fatalError(std::string_view message);

/// Formats a message and calls fatalError().
template <typename... Args>
[[noreturn]] void panic(std::format_string<Args...> format, Args&&... args)
{
    fatalError(std::vformat(format.get(), std::make_format_args(args...)));
}

namespace detail
{
/// Called by the assert macros: reports the failed expression and its location, then calls fatalError().
[[noreturn]] void assertFailed(const char* expression, const char* file, int line, std::string_view message);

/// Same as assertFailed(), with a formatted message.
template <typename... Args>
[[noreturn]] void assertFailedFormatted(const char* expression, const char* file, int line,
                                        std::format_string<Args...> format, Args&&... args)
{
    assertFailed(expression, file, line, std::vformat(format.get(), std::make_format_args(args...)));
}
} // namespace detail
} // namespace kay

// KAY_ASSERT(c) and KAY_ASSERT_MSG(c, format, args...) check programmer invariants; with asserts disabled the
// condition is not evaluated. KAY_VERIFY(c) always evaluates `c` and checks it only when asserts are enabled.
// KAY_UNREACHABLE() marks code that must never run.
#if KAY_ASSERTS_ENABLED
#    define KAY_ASSERT(condition)                                                                            \
        do                                                                                                   \
        {                                                                                                    \
            if (!(condition)) [[unlikely]]                                                                   \
            {                                                                                                \
                ::kay::detail::assertFailed(#condition, __FILE__, __LINE__, {});                             \
            }                                                                                                \
        } while (false)
#    define KAY_ASSERT_MSG(condition, ...)                                                                   \
        do                                                                                                   \
        {                                                                                                    \
            if (!(condition)) [[unlikely]]                                                                   \
            {                                                                                                \
                ::kay::detail::assertFailedFormatted(#condition, __FILE__, __LINE__, __VA_ARGS__);           \
            }                                                                                                \
        } while (false)
#    define KAY_VERIFY(condition) KAY_ASSERT(condition)
#    define KAY_UNREACHABLE() ::kay::detail::assertFailed("unreachable", __FILE__, __LINE__, {})
#else
// sizeof keeps the condition compiled (and its variables "used") without evaluating it. The `!` makes it
// valid for bit-fields too, which sizeof rejects.
#    define KAY_ASSERT(condition)                                                                            \
        do                                                                                                   \
        {                                                                                                    \
            static_cast<void>(sizeof(!(condition)));                                                         \
        } while (false)
#    define KAY_ASSERT_MSG(condition, ...) KAY_ASSERT(condition)
#    define KAY_VERIFY(condition)                                                                            \
        do                                                                                                   \
        {                                                                                                    \
            static_cast<void>(condition);                                                                    \
        } while (false)
#    if defined(KAY_COMPILER_MSVC)
#        define KAY_UNREACHABLE() __assume(false)
#    else
#        define KAY_UNREACHABLE() __builtin_unreachable()
#    endif
#endif
