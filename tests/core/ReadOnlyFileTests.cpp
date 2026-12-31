// SPDX-License-Identifier: MIT
#include <array>
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/ReadOnlyFile.h"

using kay::ReadOnlyFile;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

void write(const std::filesystem::path& path, std::string_view text)
{
    REQUIRE(kay::replaceBinaryFile(path, std::as_bytes(std::span(text))));
}

// "" when it cannot be read.
[[nodiscard]] std::string readText(const ReadOnlyFile& file, kay::u64 offset, kay::usize size)
{
    std::string text(size, '\0');
    return file.read(offset, std::as_writable_bytes(std::span(text))) ? text : std::string();
}

} // namespace

TEST_CASE("ReadOnlyFile: parts of a file, and nothing past its end")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "file.bin";
    write(path, "0123456789");
    const std::optional<ReadOnlyFile> file = ReadOnlyFile::open(path);
    REQUIRE(file.has_value());
    CHECK(file->size() == 10);
    CHECK(file->path() == path);
    CHECK(readText(*file, 0, 10) == "0123456789");
    CHECK(readText(*file, 7, 3) == "789");
    CHECK(readText(*file, 2, 1) == "2");
    CHECK(file->read(10, {}));

    const ExpectedErrors quiet;
    CHECK(readText(*file, 7, 4).empty());
    CHECK(readText(*file, 100, 1).empty());
    CHECK_FALSE(ReadOnlyFile::open(scratch.path() / "missing").has_value());
    CHECK_FALSE(ReadOnlyFile::open(scratch.path()).has_value()); // a folder
}

TEST_CASE("ReadOnlyFile: it moves, and the file it leaves is closed")
{
    const ScratchDirectory scratch;
    write(scratch.path() / "a", "first");
    write(scratch.path() / "b", "second");
    std::optional<ReadOnlyFile> a = ReadOnlyFile::open(scratch.path() / "a");
    std::optional<ReadOnlyFile> b = ReadOnlyFile::open(scratch.path() / "b");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    ReadOnlyFile moved(std::move(*a));
    CHECK(readText(moved, 0, 5) == "first");
    moved = std::move(*b);
    b.reset();
    CHECK(moved.size() == 6);
    CHECK(readText(moved, 0, 6) == "second");
}

#if defined(__linux__)
TEST_CASE("ReadOnlyFile: a file that is replaced goes on being read as it was")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "file.bin";
    write(path, "before");
    const std::optional<ReadOnlyFile> file = ReadOnlyFile::open(path);
    REQUIRE(file.has_value());
    write(path, "after!");
    CHECK(readText(*file, 0, 6) == "before");
}
#endif

TEST_CASE("ReadOnlyFile: several threads read at once")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "file.bin";
    std::string text(100'000, ' ');
    for (kay::usize i = 0; i < text.size(); ++i)
    {
        text[i] = static_cast<char>('a' + i % 23);
    }
    write(path, text);
    const std::optional<ReadOnlyFile> file = ReadOnlyFile::open(path);
    REQUIRE(file.has_value());
    std::atomic<int> wrong = 0;
    std::vector<std::thread> threads;
    for (kay::usize first = 0; first < 4; ++first)
    {
        threads.emplace_back(
            [&, first]
            {
                for (kay::usize offset = first; offset + 500 <= text.size(); offset += 997)
                {
                    if (readText(*file, offset, 500) != std::string_view(text).substr(offset, 500))
                    {
                        ++wrong;
                    }
                }
            });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    CHECK(wrong == 0);
}
