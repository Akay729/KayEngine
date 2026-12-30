// SPDX-License-Identifier: MIT
// Tests for kay::LogHistory: the last lines of the log, for a console.
#include <array>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/core/Log.h"
#include "kay/core/LogHistory.h"
#include "kay/core/Types.h"

namespace
{

using kay::LogHistory;
using kay::LogLevel;
using kay::u64;
using kay::usize;

// Keeps the messages these tests log off stderr, at a level that shows them in every build.
class QuietLog : public kay::tests::ScopedLogLevel
{
public:
    QuietLog() : ScopedLogLevel(LogLevel::Info) { kay::setStderrLogging(false); }
    ~QuietLog() { kay::setStderrLogging(true); } // the default: the logger has no getter for this flag
    QuietLog(const QuietLog&) = delete;
    QuietLog& operator=(const QuietLog&) = delete;
};

} // namespace

TEST_CASE("kay::LogHistory: gives the lines logged while it lives, with their level and their number")
{
    const QuietLog quiet;
    kay::logInfo("before");
    std::optional<LogHistory> history = LogHistory::create();
    REQUIRE(history.has_value());
    std::vector<LogHistory::Line> lines;
    CHECK_FALSE(history->update(lines));
    CHECK(lines.empty());

    kay::logInfo("first");
    kay::logWarn("second");
    kay::logDebug("below the level");
    CHECK(history->update(lines));
    REQUIRE(lines.size() == 2u);
    CHECK(lines[0].number == 1u);
    CHECK(lines[0].text.ends_with("[info ] first"));
    CHECK((lines[0].level == LogLevel::Info));
    CHECK(lines[1].number == 2u);
    CHECK((lines[1].level == LogLevel::Warn));
    CHECK_FALSE(history->update(lines));

    // Only what is new is added; a history that moves goes on.
    LogHistory moved = std::move(*history);
    history.reset();
    kay::logInfo("third");
    CHECK(moved.update(lines));
    REQUIRE(lines.size() == 3u);
    CHECK(lines[2].text.ends_with("third"));
}

TEST_CASE("kay::LogHistory: a message of several lines becomes as many lines")
{
    const QuietLog quiet;
    const std::optional<LogHistory> history = LogHistory::create();
    REQUIRE(history.has_value());
    kay::logWarn("one\n\n  two\n");
    std::vector<LogHistory::Line> lines;
    CHECK(history->update(lines));
    REQUIRE(lines.size() == 3u);
    CHECK(lines[0].text.ends_with("[warn ] one"));
    CHECK(lines[1].text.empty());
    CHECK(lines[2].text == "  two");
    CHECK((lines[2].level == LogLevel::Warn));
    CHECK(lines[2].number == 3u);
}

TEST_CASE("kay::LogHistory: keeps the last lines only, whether read often or seldom")
{
    const QuietLog quiet;
    const std::optional<LogHistory> history = LogHistory::create(4);
    REQUIRE(history.has_value());
    std::vector<LogHistory::Line> often;
    for (int i = 1; i <= 10; ++i)
    {
        kay::logInfo("line {}", i);
        CHECK(history->update(often));
    }
    std::vector<LogHistory::Line> seldom;
    CHECK(history->update(seldom));
    for (const std::vector<LogHistory::Line>* const lines : {&often, &seldom})
    {
        REQUIRE(lines->size() == 4u);
        for (usize i = 0; i < 4; ++i)
        {
            CHECK((*lines)[i].number == u64{7} + i);
            CHECK((*lines)[i].text.ends_with("line " + std::to_string(7 + i)));
        }
    }
    // More lines than it keeps since the last reading.
    for (int i = 11; i <= 30; ++i)
    {
        kay::logInfo("line {}", i);
    }
    CHECK(history->update(often));
    REQUIRE(often.size() == 4u);
    CHECK(often.front().number == 27u);
    CHECK(often.back().number == 30u);
}

TEST_CASE("kay::LogHistory: other threads can log while the lines are read")
{
    const QuietLog quiet;
    const std::optional<LogHistory> history = LogHistory::create(64);
    REQUIRE(history.has_value());
    constexpr int kMessages = 500;
    std::array<std::thread, 2> threads;
    for (std::thread& thread : threads)
    {
        thread = std::thread(
            []
            {
                for (int i = 0; i < kMessages; ++i)
                {
                    kay::logInfo("message {}", i);
                }
            });
    }
    std::vector<LogHistory::Line> lines;
    bool ordered = true;
    while (lines.empty() || lines.back().number < 2 * kMessages)
    {
        history->update(lines);
        for (usize i = 1; i < lines.size(); ++i)
        {
            ordered = ordered && lines[i].number == lines[i - 1].number + 1;
        }
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    CHECK(ordered);
    CHECK(lines.size() == 64u);
}

TEST_CASE("kay::LogHistory: needs a free log sink")
{
    const kay::tests::ExpectedErrors expected;
    std::vector<LogHistory> histories;
    for (int i = 0; i < 9; ++i)
    {
        std::optional<LogHistory> history = LogHistory::create(1);
        if (!history)
        {
            break;
        }
        histories.push_back(std::move(*history));
    }
    CHECK(histories.size() <= 8u);
    CHECK_FALSE(LogHistory::create().has_value());
    histories.clear();
    CHECK(LogHistory::create().has_value());
}
