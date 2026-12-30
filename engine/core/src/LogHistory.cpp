// SPDX-License-Identifier: MIT
#include "kay/core/LogHistory.h"

#include <algorithm>
#include <mutex>
#include <string_view>
#include <utility>

namespace kay
{
struct LogHistory::Impl
{
    // The sink writes from the thread that logs, update reads from its own. Nothing logs while holding it.
    std::mutex mutex;
    // A ring: line `number` is at (number - 1) % capacity.
    std::vector<Line> ring;
    usize capacity = 0;
    u64 newest = 0; // the number of the last line; 0 before the first
    LogSinkId sinkId = 0;

    [[nodiscard]] Line& line(u64 number) { return ring[static_cast<usize>((number - 1) % capacity)]; }

    // Called under the logger mutex, one message at a time.
    static void receive(const LogRecord& record, void* userData)
    {
        Impl& impl = *static_cast<Impl*>(userData);
        const std::string message = formatLogLine(record);
        std::string_view rest = message;
        while (rest.ends_with('\n'))
        {
            rest.remove_suffix(1);
        }
        const std::scoped_lock lock(impl.mutex);
        for (;;)
        {
            const usize end = rest.find('\n');
            impl.add(record.level, rest.substr(0, end));
            if (end == std::string_view::npos)
            {
                return;
            }
            rest.remove_prefix(end + 1);
        }
    }

    void add(LogLevel level, std::string_view text)
    {
        ++newest;
        if (ring.size() < capacity)
        {
            ring.emplace_back();
        }
        Line& added = line(newest);
        added.number = newest;
        added.level = level;
        added.text = text; // keeps the memory of the line it replaces
    }
};

std::optional<LogHistory> LogHistory::create(usize capacity)
{
    auto impl = std::make_unique<Impl>();
    impl->capacity = std::max<usize>(capacity, 1);
    impl->sinkId = addLogSink(&Impl::receive, impl.get());
    if (impl->sinkId == 0)
    {
        logError("Cannot keep the last lines of the log: all the log sinks are taken");
        return std::nullopt;
    }
    return LogHistory(std::move(impl));
}

LogHistory::LogHistory(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

LogHistory::~LogHistory()
{
    if (m_impl != nullptr)
    {
        removeLogSink(m_impl->sinkId);
    }
}

LogHistory::LogHistory(LogHistory&& other) noexcept = default;

LogHistory& LogHistory::operator=(LogHistory&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            removeLogSink(m_impl->sinkId);
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

bool LogHistory::update(std::vector<Line>& lines) const
{
    const std::scoped_lock lock(m_impl->mutex);
    const u64 newest = m_impl->newest;
    const u64 known = lines.empty() ? 0 : lines.back().number;
    if (known == newest)
    {
        return false;
    }
    const u64 oldest = newest - m_impl->ring.size() + 1;
    std::erase_if(lines, [oldest](const Line& line) { return line.number < oldest; });
    for (u64 number = std::max(known + 1, oldest); number <= newest; ++number)
    {
        lines.push_back(m_impl->line(number));
    }
    return true;
}
} // namespace kay
