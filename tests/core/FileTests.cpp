// SPDX-License-Identifier: MIT
// Tests for the file helpers: binary and text round trips in a unique temporary directory, plus failures.

#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"

namespace
{

// A new directory under the system temp directory, deleted with its content when the test ends.
class ScratchDirectory
{
public:
    ScratchDirectory()
    {
        std::error_code error;
        const std::filesystem::path tempRoot = std::filesystem::temp_directory_path(error);
        REQUIRE_FALSE(error);
        m_path = tempRoot / std::format("kay-file-tests-{}", kay::monotonicNanoseconds());
        // Fails when the path exists: never use, and later delete, a directory this test did not create.
        REQUIRE(std::filesystem::create_directory(m_path, error));
    }
    ~ScratchDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(m_path, error);
    }
    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return m_path; }

private:
    std::filesystem::path m_path;
};

// Counts the Error records logged while it lives and keeps them off stderr, because the failures these tests
// provoke are expected. Restores the logger on destruction.
class ErrorLogCapture
{
public:
    ErrorLogCapture() : m_previousLevel(kay::logLevel())
    {
        kay::setStderrLogging(false);
        kay::setLogLevel(kay::LogLevel::Trace);
        m_sinkId = kay::addLogSink(&ErrorLogCapture::receive, this);
    }
    ~ErrorLogCapture()
    {
        kay::removeLogSink(m_sinkId);
        kay::setLogLevel(m_previousLevel);
        kay::setStderrLogging(true); // the default: the logger has no getter for this flag
    }
    ErrorLogCapture(const ErrorLogCapture&) = delete;
    ErrorLogCapture& operator=(const ErrorLogCapture&) = delete;

    [[nodiscard]] bool isActive() const { return m_sinkId != 0; }
    [[nodiscard]] kay::u32 errorCount() const { return m_errorCount; }

private:
    static void receive(const kay::LogRecord& record, void* userData)
    {
        if (record.level == kay::LogLevel::Error)
        {
            ++static_cast<ErrorLogCapture*>(userData)->m_errorCount;
        }
    }

    kay::LogLevel m_previousLevel;
    kay::LogSinkId m_sinkId = 0;
    kay::u32 m_errorCount = 0;
};

// Every byte value appears, including CR, LF and Ctrl-Z, which text-mode I/O would alter.
std::vector<std::byte> makeTestBytes(std::size_t count)
{
    std::vector<std::byte> bytes(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        bytes[i] = static_cast<std::byte>((i * 7u + 3u) % 256u);
    }
    return bytes;
}

// Copies UTF-8 code units into a std::string, the form toUtf8String() returns.
std::string toCharString(std::u8string_view text)
{
    std::string result;
    result.reserve(text.size());
    for (const char8_t unit : text)
    {
        result.push_back(static_cast<char>(unit));
    }
    return result;
}

} // namespace

TEST_CASE("File: binary data survives a write/read round trip, and writing truncates")
{
    const ScratchDirectory scratch;
    const std::filesystem::path file = scratch.path() / "data.bin";
    const std::vector<std::byte> data = makeTestBytes(70'000); // larger than common I/O buffers

    REQUIRE(kay::writeBinaryFile(file, data));
    const std::optional<std::vector<std::byte>> loaded = kay::readBinaryFile(file);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->size() == data.size());
    const bool sameBytes = *loaded == data; // a plain bool: doctest would print all 70000 bytes on failure
    CHECK(sameBytes);

    REQUIRE(kay::writeBinaryFile(file, std::span(data).first(10)));
    const std::optional<std::vector<std::byte>> truncated = kay::readBinaryFile(file);
    REQUIRE(truncated.has_value());
    CHECK(*truncated == std::vector<std::byte>(data.begin(), data.begin() + 10));
}

TEST_CASE("File: an empty file is valid")
{
    const ScratchDirectory scratch;
    const std::filesystem::path file = scratch.path() / "empty.bin";

    REQUIRE(kay::writeBinaryFile(file, {}));
    std::error_code error;
    CHECK(std::filesystem::is_regular_file(file, error));
    CHECK(std::filesystem::file_size(file, error) == 0u);

    const std::optional<std::vector<std::byte>> bytes = kay::readBinaryFile(file);
    REQUIRE(bytes.has_value());
    CHECK(bytes->empty());
    const std::optional<std::string> text = kay::readTextFile(file);
    REQUIRE(text.has_value());
    CHECK(text->empty());
}

TEST_CASE("File: readTextFile returns the exact bytes of the file")
{
    const ScratchDirectory scratch;
    const std::filesystem::path file = scratch.path() / "text.txt";
    // CRLF must survive untouched (no newline translation) and UTF-8 is just bytes.
    const std::string text = toCharString(u8"first line\nsecond line\r\ncaffè ☕ without a final newline");

    REQUIRE(kay::writeBinaryFile(file, std::as_bytes(std::span(text))));
    const std::optional<std::string> loaded = kay::readTextFile(file);
    REQUIRE(loaded.has_value());
    CHECK(*loaded == text);
}

TEST_CASE("File: non-ASCII paths work, and toUtf8String keeps them intact")
{
    const ScratchDirectory scratch;
    const std::u8string_view name = u8"caffè ☕.bin";
    CHECK(kay::toUtf8String(std::filesystem::path(name)) == toCharString(name));

    const std::filesystem::path file = scratch.path() / std::filesystem::path(name);
    const std::vector<std::byte> data = makeTestBytes(256);
    REQUIRE(kay::writeBinaryFile(file, data));
    const std::optional<std::vector<std::byte>> loaded = kay::readBinaryFile(file);
    REQUIRE(loaded.has_value());
    CHECK(*loaded == data);
}

TEST_CASE("File: failures return nothing and log one error each")
{
    const ScratchDirectory scratch;
    const std::filesystem::path missing = scratch.path() / "missing.bin";
    ErrorLogCapture errors; // not const: its sink callback updates the count
    REQUIRE(errors.isActive());

    CHECK_FALSE(kay::readBinaryFile(missing).has_value());
    CHECK(errors.errorCount() == 1u);
    CHECK_FALSE(kay::readTextFile(missing).has_value());
    CHECK(errors.errorCount() == 2u);
    // A directory cannot be opened as a file for writing.
    CHECK_FALSE(kay::writeBinaryFile(scratch.path(), makeTestBytes(4)));
    CHECK(errors.errorCount() == 3u);
}
