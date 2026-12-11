// SPDX-License-Identifier: MIT
// Tests for the logger: formatting, level filtering and custom sinks. The logger is process-wide state, so
// every test runs inside a LoggerTestScope that puts it back the way it found it.
//
// Levels are compared by name (kay::toString(level) == "info"), never as `level == LogLevel::Info` inside
// CHECK: doctest stringifies operands with an unqualified toString() call, argument-dependent lookup picks
// kay::toString(LogLevel), and its std::string_view result does not compile where doctest expects a String.

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace
{

struct CapturedRecord
{
    kay::LogLevel level;
    kay::f64 timeSeconds;
    std::string message;
};

// Copies every record it receives: LogRecord::message is only valid during the sink call.
struct CaptureSink
{
    std::vector<CapturedRecord> records;

    static void receive(const kay::LogRecord& record, void* userData)
    {
        auto* self = static_cast<CaptureSink*>(userData);
        self->records.push_back({record.level, record.timeSeconds, std::string(record.message)});
    }
};

// Logs from inside its callback, as an assert firing inside a sink would.
struct ReentrantSink
{
    std::vector<std::string> messages;

    static void receive(const kay::LogRecord& record, void* userData)
    {
        auto* self = static_cast<ReentrantSink*>(userData);
        self->messages.emplace_back(record.message);
        // Only on the first record, so a logger that wrongly feeds nested messages back to the sinks fails
        // the test instead of recursing forever.
        if (self->messages.size() == 1u)
        {
            kay::logMessage(kay::LogLevel::Warn, "nested log call from a sink (expected test output)");
        }
    }
};

// Restores the minimum level and the stderr sink and removes the sinks it registered, even when a REQUIRE
// ends the test early. Stderr output is off meanwhile: these tests log on purpose.
class LoggerTestScope
{
public:
    LoggerTestScope() : m_previousLevel(kay::logLevel()) { kay::setStderrLogging(false); }
    ~LoggerTestScope()
    {
        for (const kay::LogSinkId id : m_sinkIds)
        {
            kay::removeLogSink(id);
        }
        kay::setLogLevel(m_previousLevel);
        kay::setStderrLogging(true); // the default: the logger has no getter for this flag
    }
    LoggerTestScope(const LoggerTestScope&) = delete;
    LoggerTestScope& operator=(const LoggerTestScope&) = delete;

    // Registers a sink that is removed automatically; returns 0 when the logger refuses it.
    [[nodiscard]] kay::LogSinkId addSink(kay::LogSinkFn sink, void* userData)
    {
        const kay::LogSinkId id = kay::addLogSink(sink, userData);
        if (id != 0)
        {
            m_sinkIds.push_back(id);
        }
        return id;
    }

    void removeSink(kay::LogSinkId id)
    {
        kay::removeLogSink(id);
        std::erase(m_sinkIds, id);
    }

private:
    kay::LogLevel m_previousLevel;
    std::vector<kay::LogSinkId> m_sinkIds;
};

} // namespace

TEST_CASE("Log: level names")
{
    CHECK(kay::toString(kay::LogLevel::Trace) == "trace");
    CHECK(kay::toString(kay::LogLevel::Debug) == "debug");
    CHECK(kay::toString(kay::LogLevel::Info) == "info");
    CHECK(kay::toString(kay::LogLevel::Warn) == "warn");
    CHECK(kay::toString(kay::LogLevel::Error) == "error");
    CHECK(kay::toString(kay::LogLevel::Fatal) == "fatal");
    CHECK(kay::toString(kay::LogLevel::Off) == "off");
}

TEST_CASE("Log: sinks receive formatted messages with their level")
{
    LoggerTestScope scope;
    kay::setLogLevel(kay::LogLevel::Trace);
    CaptureSink capture;
    REQUIRE(scope.addSink(&CaptureSink::receive, &capture) != 0u);

    kay::logTrace("trace {}", 1);
    kay::logDebug("debug {} {}", "two", 2.5);
    kay::logInfo("info {:>4}|", 42);
    kay::logWarn("warn {}", std::string_view("view"));
    kay::logError("error without arguments");
    kay::logMessage(kay::LogLevel::Info, "verbatim {}"); // a finished message: braces are not format fields

    REQUIRE(capture.records.size() == 6u);
    CHECK(kay::toString(capture.records[0].level) == "trace");
    CHECK(capture.records[0].message == "trace 1");
    CHECK(kay::toString(capture.records[1].level) == "debug");
    CHECK(capture.records[1].message == "debug two 2.5");
    CHECK(kay::toString(capture.records[2].level) == "info");
    CHECK(capture.records[2].message == "info   42|");
    CHECK(kay::toString(capture.records[3].level) == "warn");
    CHECK(capture.records[3].message == "warn view");
    CHECK(kay::toString(capture.records[4].level) == "error");
    CHECK(capture.records[4].message == "error without arguments");
    CHECK(kay::toString(capture.records[5].level) == "info");
    CHECK(capture.records[5].message == "verbatim {}");

    // Timestamps count seconds since the logger started, so they never go backwards.
    CHECK(capture.records[0].timeSeconds >= 0.0);
    for (std::size_t i = 1; i < capture.records.size(); ++i)
    {
        CHECK(capture.records[i].timeSeconds >= capture.records[i - 1].timeSeconds);
    }
}

TEST_CASE("Log: messages below the minimum level are filtered out")
{
    LoggerTestScope scope;
    CaptureSink capture;
    REQUIRE(scope.addSink(&CaptureSink::receive, &capture) != 0u);

    kay::setLogLevel(kay::LogLevel::Warn);
    CHECK(kay::toString(kay::logLevel()) == "warn");
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Trace));
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Debug));
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Info));
    CHECK(kay::isLogEnabled(kay::LogLevel::Warn));
    CHECK(kay::isLogEnabled(kay::LogLevel::Error));
    CHECK(kay::isLogEnabled(kay::LogLevel::Fatal));
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Off)); // Off is a threshold, never a message level

    kay::logTrace("hidden");
    kay::logDebug("hidden");
    kay::logInfo("hidden {}", 0);
    kay::logMessage(kay::LogLevel::Info, "hidden");
    kay::logWarn("shown {}", 1);
    kay::logError("shown {}", 2);
    REQUIRE(capture.records.size() == 2u);
    CHECK(capture.records[0].message == "shown 1");
    CHECK(capture.records[1].message == "shown 2");

    kay::setLogLevel(kay::LogLevel::Off);
    CHECK(kay::toString(kay::logLevel()) == "off");
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Fatal));
    kay::logError("hidden");
    CHECK(capture.records.size() == 2u);

    kay::setLogLevel(kay::LogLevel::Trace);
    CHECK(kay::isLogEnabled(kay::LogLevel::Trace));
    CHECK_FALSE(kay::isLogEnabled(kay::LogLevel::Off));
}

TEST_CASE("Log: removeLogSink stops delivery")
{
    LoggerTestScope scope;
    kay::setLogLevel(kay::LogLevel::Info);
    CaptureSink kept;
    CaptureSink removed;
    const kay::LogSinkId keptId = scope.addSink(&CaptureSink::receive, &kept);
    const kay::LogSinkId removedId = scope.addSink(&CaptureSink::receive, &removed);
    REQUIRE(keptId != 0u);
    REQUIRE(removedId != 0u);
    CHECK(keptId != removedId);

    kay::logInfo("first");
    scope.removeSink(removedId);
    kay::logInfo("second");
    CHECK(kept.records.size() == 2u);
    REQUIRE(removed.records.size() == 1u);
    CHECK(removed.records[0].message == "first");

    // Unknown ids are ignored: the invalid id 0 and an id that was already removed.
    kay::removeLogSink(0);
    kay::removeLogSink(removedId);
    kay::logInfo("third");
    CHECK(kept.records.size() == 3u);
    CHECK(removed.records.size() == 1u);
}

TEST_CASE("Log: addLogSink rejects a null sink and accepts at most 8 sinks")
{
    LoggerTestScope scope;
    kay::setLogLevel(kay::LogLevel::Info);
    CHECK(scope.addSink(nullptr, nullptr) == 0u);

    constexpr std::size_t kMaxSinks = 8;
    std::array<CaptureSink, kMaxSinks> captures;
    std::array<kay::LogSinkId, kMaxSinks> ids{};
    for (std::size_t i = 0; i < kMaxSinks; ++i)
    {
        ids[i] = scope.addSink(&CaptureSink::receive, &captures[i]);
        CHECK(ids[i] != 0u);
    }
    CaptureSink overflow;
    CHECK(scope.addSink(&CaptureSink::receive, &overflow) == 0u);

    kay::logWarn("to every sink");
    for (const CaptureSink& capture : captures)
    {
        CHECK(capture.records.size() == 1u);
    }
    CHECK(overflow.records.empty());

    // Removing a sink frees its slot.
    scope.removeSink(ids[3]);
    CHECK(scope.addSink(&CaptureSink::receive, &overflow) != 0u);
}

TEST_CASE("Log: a sink can log without deadlocking, and the nested message skips the sinks")
{
    LoggerTestScope scope;
    kay::setLogLevel(kay::LogLevel::Info);
    ReentrantSink sink;
    REQUIRE(scope.addSink(&ReentrantSink::receive, &sink) != 0u);

    kay::logWarn("outer message"); // without the re-entrancy guard this would deadlock on the logger mutex

    REQUIRE(sink.messages.size() == 1u);
    CHECK(sink.messages[0] == "outer message");
}
