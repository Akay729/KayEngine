// SPDX-License-Identifier: MIT
// Tests for the file helpers: binary and text round trips in a unique temporary directory, plus failures.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace
{

using kay::tests::ScratchDirectory;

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

TEST_CASE("File: replaceBinaryFile changes the file all at once and leaves nothing beside it")
{
    const ScratchDirectory scratch;
    const std::filesystem::path file = scratch.path() / "data.bin";
    const auto entries = [&scratch]
    {
        std::error_code error;
        std::size_t count = 0;
        for (std::filesystem::directory_iterator entry(scratch.path(), error), end; !error && entry != end;
             entry.increment(error))
        {
            ++count;
        }
        REQUIRE_FALSE(error);
        return count;
    };

    // A new file, then a shorter one in its place.
    REQUIRE(kay::replaceBinaryFile(file, makeTestBytes(1000)));
    REQUIRE(kay::replaceBinaryFile(file, makeTestBytes(10)));
    const std::optional<std::vector<std::byte>> loaded = kay::readBinaryFile(file);
    REQUIRE(loaded.has_value());
    CHECK(*loaded == makeTestBytes(10));
    CHECK(entries() == 1u);

    // Where the temporary file cannot be written, the previous file stays as it was.
    std::error_code error;
    REQUIRE(std::filesystem::create_directory(scratch.path() / "data.bin.tmp", error));
    REQUIRE(kay::writeBinaryFile(scratch.path() / "data.bin.tmp" / "inside", makeTestBytes(1)));
    {
        ErrorLogCapture errors; // not const: its sink callback updates the count
        REQUIRE(errors.isActive());
        CHECK_FALSE(kay::replaceBinaryFile(file, makeTestBytes(20)));
        CHECK(errors.errorCount() == 1u);
    }
    CHECK(kay::readBinaryFile(file) == makeTestBytes(10));

    // A folder that is not empty cannot be replaced by a file: the temporary file goes away.
    const std::filesystem::path folder = scratch.path() / "folder";
    REQUIRE(std::filesystem::create_directory(folder, error));
    REQUIRE(kay::writeBinaryFile(folder / "inside", makeTestBytes(1)));
    {
        ErrorLogCapture errors; // not const: its sink callback updates the count
        REQUIRE(errors.isActive());
        CHECK_FALSE(kay::replaceBinaryFile(folder, makeTestBytes(20)));
        CHECK(errors.errorCount() == 1u);
    }
    CHECK(entries() == 3u); // data.bin, the folder data.bin.tmp made above, and folder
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
