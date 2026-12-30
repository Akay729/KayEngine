// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace kay
{
/// Keeps the last lines of the log while it lives, for whoever shows them, such as a console. Create it
/// early: it knows only what is logged from then on.
class LogHistory
{
public:
    /// A line of text: a message that spans several becomes as many lines, with the same level.
    struct Line
    {
        u64 number = 0; // 1 for the first line since the history exists, one more for each line after it
        LogLevel level = LogLevel::Info;
        std::string
            text; // as in the log file (formatLogLine); the lines after the first of a message are bare
    };

    static constexpr usize kDefaultCapacity = 1000;

    /// Keeps the last `capacity` lines, at least one. On failure logs an Error and returns nullopt: a free
    /// sink slot is needed, at most 8 at a time (addLogSink).
    [[nodiscard]] static std::optional<LogHistory> create(usize capacity = kDefaultCapacity);
    /// Stops listening to the log.
    ~LogHistory();
    LogHistory(LogHistory&& other) noexcept;
    LogHistory& operator=(LogHistory&& other) noexcept;
    LogHistory(const LogHistory&) = delete;
    LogHistory& operator=(const LogHistory&) = delete;

    /// Brings `lines`, empty the first time and then as this function left it, up to date with the lines
    /// kept, oldest first: only the new ones are copied. False when there is nothing new. From any thread.
    bool update(std::vector<Line>& lines) const;

private:
    struct Impl;
    explicit LogHistory(std::unique_ptr<Impl> impl);

    // On the heap, so that its address, which the log sink holds, does not change when the LogHistory moves.
    std::unique_ptr<Impl> m_impl;
};
} // namespace kay
