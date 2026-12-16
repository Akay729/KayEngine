// SPDX-License-Identifier: MIT
#include "kay/core/Log.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <format>
#include <mutex>
#include <string>
#include <string_view>

#include "kay/core/Config.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"

#if defined(KAY_PLATFORM_LINUX)
#    include <unistd.h>
#endif

namespace kay
{
namespace
{
constexpr usize kMaxSinks = 8;
#if KAY_ASSERTS_ENABLED
constexpr LogLevel kDefaultLogLevel = LogLevel::Debug;
#else
constexpr LogLevel kDefaultLogLevel = LogLevel::Info;
#endif

struct SinkSlot
{
    LogSinkFn fn = nullptr;
    void* userData = nullptr;
    LogSinkId id = 0;
};

bool stderrSupportsColor()
{
#if defined(KAY_PLATFORM_LINUX)
    return ::isatty(::fileno(stderr)) != 0;
#else
    return false; // Windows consoles only process ANSI sequences when the application enables them
#endif
}

// The logger configuration is the one documented exception to the "no mutable global state" rule. The level
// and the stderr flag are atomics, read by every log call without locking. `outputMutex` serializes the
// output (stderr lines and sink calls) and guards the sink table.
struct LoggerState
{
    std::atomic<LogLevel> minLevel{kDefaultLogLevel};
    std::atomic<bool> stderrEnabled{true};
    const bool stderrColors = stderrSupportsColor();
    const Stopwatch uptime; // started when the logger is first used
    std::mutex outputMutex;
    std::array<SinkSlot, kMaxSinks> sinks{};
    LogSinkId nextSinkId = 1;
};

LoggerState& loggerState()
{
    // Created on first use and never destroyed, so that logging keeps working while other static objects are
    // destroyed at exit.
    static LoggerState& state = *new LoggerState();
    return state;
}

// True while this thread is inside dispatch(), that is while it holds `outputMutex`.
thread_local bool insideDispatch = false;

std::string_view ansiColor(LogLevel level)
{
    switch (level)
    {
        case LogLevel::Trace:
        case LogLevel::Debug:
            return "\x1b[2m"; // dim
        case LogLevel::Warn:
            return "\x1b[33m"; // yellow
        case LogLevel::Error:
        case LogLevel::Fatal:
            return "\x1b[31m"; // red
        case LogLevel::Info:
        case LogLevel::Off:
            break;
    }
    return {};
}

void writeToStderr(const LoggerState& state, const LogRecord& record)
{
    const std::string_view color = state.stderrColors ? ansiColor(record.level) : std::string_view{};
    const std::string_view colorReset = color.empty() ? std::string_view{} : std::string_view{"\x1b[0m"};
    // One fwrite per line, so the line is not interleaved with other output to stderr.
    const std::string line = std::format("{}{}{}\n", color, formatLogLine(record), colorReset);
    std::fwrite(line.data(), 1, line.size(), stderr);
    if (record.level == LogLevel::Fatal)
    {
        std::fflush(stderr); // abort() follows, and it does not flush stdio buffers
    }
}

// Delivers a message without level filtering.
void dispatch(LogLevel level, std::string_view message)
{
    LoggerState& state = loggerState();
    if (insideDispatch)
    {
        // Nested call from a sink on this thread (it logged, or an assert failed inside it). The mutex is
        // already held, so locking again would deadlock: write the line straight to stderr, skip the sinks.
        writeToStderr(state, LogRecord{level, state.uptime.elapsedSeconds(), message});
        return;
    }

    const std::scoped_lock lock(state.outputMutex);
    insideDispatch = true;
    // Timestamp taken under the lock, so that the output is in time order.
    const LogRecord record{level, state.uptime.elapsedSeconds(), message};
    // Fatal errors always reach stderr: the process aborts next, and sinks may never get to show them.
    if (level == LogLevel::Fatal || state.stderrEnabled.load(std::memory_order_relaxed))
    {
        writeToStderr(state, record);
    }
    for (const SinkSlot& slot : state.sinks)
    {
        if (slot.fn != nullptr)
        {
            slot.fn(record, slot.userData);
        }
    }
    insideDispatch = false;
}

// Locks `outputMutex`, unless this thread already holds it because a sink is adding or removing sinks.
std::unique_lock<std::mutex> lockSinks(LoggerState& state)
{
    std::unique_lock<std::mutex> lock(state.outputMutex, std::defer_lock);
    if (!insideDispatch)
    {
        lock.lock();
    }
    return lock;
}
} // namespace

std::string_view toString(LogLevel level)
{
    switch (level)
    {
        case LogLevel::Trace:
            return "trace";
        case LogLevel::Debug:
            return "debug";
        case LogLevel::Info:
            return "info";
        case LogLevel::Warn:
            return "warn";
        case LogLevel::Error:
            return "error";
        case LogLevel::Fatal:
            return "fatal";
        case LogLevel::Off:
            return "off";
    }
    return "unknown";
}

std::string formatLogLine(const LogRecord& record)
{
    return std::format("[{:9.3f}] [{:<5}] {}", record.timeSeconds, toString(record.level), record.message);
}

void setLogLevel(LogLevel minLevel)
{
    loggerState().minLevel.store(minLevel, std::memory_order_relaxed);
}

LogLevel logLevel()
{
    return loggerState().minLevel.load(std::memory_order_relaxed);
}

bool isLogEnabled(LogLevel level)
{
    return level != LogLevel::Off && level >= logLevel();
}

void setStderrLogging(bool enabled)
{
    loggerState().stderrEnabled.store(enabled, std::memory_order_relaxed);
}

LogSinkId addLogSink(LogSinkFn sink, void* userData)
{
    if (sink == nullptr)
    {
        return 0;
    }
    LoggerState& state = loggerState();
    const std::unique_lock<std::mutex> lock = lockSinks(state);
    for (SinkSlot& slot : state.sinks)
    {
        if (slot.fn == nullptr)
        {
            slot = SinkSlot{sink, userData, state.nextSinkId};
            ++state.nextSinkId;
            if (state.nextSinkId == 0)
            {
                state.nextSinkId = 1; // wrapped around: 0 is the invalid id
            }
            return slot.id;
        }
    }
    return 0;
}

void removeLogSink(LogSinkId id)
{
    if (id == 0)
    {
        return;
    }
    LoggerState& state = loggerState();
    const std::unique_lock<std::mutex> lock = lockSinks(state);
    for (SinkSlot& slot : state.sinks)
    {
        if (slot.id == id)
        {
            slot = SinkSlot{};
            return;
        }
    }
}

void logMessage(LogLevel level, std::string_view message)
{
    if (isLogEnabled(level))
    {
        dispatch(level, message);
    }
}

void logFormatted(LogLevel level, std::string_view format, std::format_args args)
{
    if (isLogEnabled(level))
    {
        dispatch(level, std::vformat(format, args));
    }
}

namespace detail
{
// Declared in Assert.cpp rather than in Log.h: only fatalError() may bypass the level filter.
void logUnfiltered(LogLevel level, std::string_view message)
{
    dispatch(level, message);
}
} // namespace detail
} // namespace kay
