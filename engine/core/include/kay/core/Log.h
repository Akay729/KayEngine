// SPDX-License-Identifier: MIT
#pragma once

#include <format>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay
{
/// Severity of a message, in increasing order. As a minimum level, `Off` disables logging.
enum class LogLevel : u8
{
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
    Off,
};

/// Lower-case name of a level: "trace", "debug", "info", "warn", "error", "fatal" or "off".
[[nodiscard]] std::string_view toString(LogLevel level);

/// What a sink receives for each message.
struct LogRecord
{
    LogLevel level;
    f64 timeSeconds;          // seconds since the logger started (first use)
    std::string_view message; // valid only during the sink call
};

/// The text of a record as the stderr output shows it, without colors and without the final newline, such as
/// "[    1.234] [info ] Device created".
[[nodiscard]] std::string formatLogLine(const LogRecord& record);

/// Sinks are called one at a time, under the logger mutex. A sink may log (that nested message goes to stderr
/// only) and may add or remove sinks. It must not wait for another thread that logs, and must not throw
/// (kay-core is built without exceptions).
using LogSinkFn = void (*)(const LogRecord& record, void* userData);
using LogSinkId = u32; // 0 = invalid

/// Sets the minimum level that is logged. Default: Debug when asserts are enabled, Info otherwise.
void setLogLevel(LogLevel minLevel);

/// The current minimum level.
[[nodiscard]] LogLevel logLevel();

/// True when messages of `level` are logged: `level >= logLevel()` and `level != Off`.
[[nodiscard]] bool isLogEnabled(LogLevel level);

/// Enables or disables the built-in stderr output (on by default). Fatal errors are written to stderr anyway.
void setStderrLogging(bool enabled);

/// Registers a sink (at most 8). Returns 0 when `sink` is null or all slots are taken.
[[nodiscard]] LogSinkId addLogSink(LogSinkFn sink, void* userData);

/// Unregisters a sink: once this returns, the sink is not called again. Unknown ids are ignored.
void removeLogSink(LogSinkId id);

/// Logs an already formatted message, if `level` is enabled.
void logMessage(LogLevel level, std::string_view message);

/// Formats with std::vformat and logs, if `level` is enabled. `format` must be valid for `args` (the log*
/// functions below check it at compile time).
void logFormatted(LogLevel level, std::string_view format, std::format_args args);

// Formatted logging. The format string is checked at compile time; the arguments are only formatted when the
// level is enabled. make_format_args() takes lvalues, which the named parameters are.

template <typename... Args>
void logTrace(std::format_string<Args...> format, Args&&... args)
{
    if (isLogEnabled(LogLevel::Trace))
    {
        logFormatted(LogLevel::Trace, format.get(), std::make_format_args(args...));
    }
}

template <typename... Args>
void logDebug(std::format_string<Args...> format, Args&&... args)
{
    if (isLogEnabled(LogLevel::Debug))
    {
        logFormatted(LogLevel::Debug, format.get(), std::make_format_args(args...));
    }
}

template <typename... Args>
void logInfo(std::format_string<Args...> format, Args&&... args)
{
    if (isLogEnabled(LogLevel::Info))
    {
        logFormatted(LogLevel::Info, format.get(), std::make_format_args(args...));
    }
}

template <typename... Args>
void logWarn(std::format_string<Args...> format, Args&&... args)
{
    if (isLogEnabled(LogLevel::Warn))
    {
        logFormatted(LogLevel::Warn, format.get(), std::make_format_args(args...));
    }
}

template <typename... Args>
void logError(std::format_string<Args...> format, Args&&... args)
{
    if (isLogEnabled(LogLevel::Error))
    {
        logFormatted(LogLevel::Error, format.get(), std::make_format_args(args...));
    }
}
} // namespace kay
