// SPDX-License-Identifier: MIT
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/io/FileSystem.h"

using kay::io::DirectoryEntry;
using kay::io::FileInfo;
using kay::io::FileSystem;
using kay::io::MountAccess;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

// A folder with content/ (a.txt, and scenes/room.txt), user/ (empty) and secret.txt, which is outside both.
struct Folders
{
    Folders()
    {
        std::error_code error;
        std::filesystem::create_directories(content / "scenes", error);
        REQUIRE_FALSE(error);
        std::filesystem::create_directory(user, error);
        REQUIRE_FALSE(error);
        write(content / "a.txt", "0123456789");
        write(content / "scenes" / "room.txt", "room");
        write(scratch.path() / "secret.txt", "secret");
        REQUIRE(files.mount("content", content));
        REQUIRE(files.mount("user", user, MountAccess::ReadWrite));
    }

    static void write(const std::filesystem::path& path, std::string_view text)
    {
        REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(text))));
    }

    ScratchDirectory scratch;
    std::filesystem::path content = scratch.path() / "content";
    std::filesystem::path user = scratch.path() / "user";
    FileSystem files;
};

} // namespace

TEST_CASE("io::FileSystem: a logical path reads the file in the folder behind its mount")
{
    const Folders folders;
    CHECK(folders.files.readText("content:/a.txt") == "0123456789");
    CHECK(folders.files.readText("content:/scenes/room.txt") == "room");
    const std::optional<std::vector<std::byte>> bytes = folders.files.readFile("content:/scenes/room.txt");
    REQUIRE(bytes.has_value());
    CHECK(bytes->size() == 4u);
    CHECK(folders.files.nativePath("content:/scenes/room.txt") ==
          std::filesystem::absolute(folders.content) / "scenes" / "room.txt");
    // Where something could be, too.
    CHECK(folders.files.nativePath("user:/new/file") ==
          std::filesystem::absolute(folders.user) / "new" / "file");

    // The same file written in other ways.
    CHECK(folders.files.readText("content://scenes/./room.txt") == "room");
    CHECK(folders.files.readText("content:/scenes/../a.txt") == "0123456789");

    const ExpectedErrors quiet;
    CHECK_FALSE(folders.files.readText("content:/missing.txt").has_value());
    CHECK_FALSE(folders.files.readText("content:/scenes").has_value());
}

TEST_CASE("io::FileSystem: a path cannot leave its mount")
{
    const Folders folders;
    const ExpectedErrors quiet;
    for (const std::string_view path :
         {"content:/../secret.txt", "content:/scenes/../../secret.txt", "content:/scenes/../../content/a.txt",
          "content:/..", "content:/..\\secret.txt", "content:/C:/secret.txt", "content:/D:secret.txt",
          "user:/../secret.txt"})
    {
        CAPTURE(path);
        CHECK_FALSE(folders.files.readText(path).has_value());
        CHECK_FALSE(folders.files.info(path).has_value());
        CHECK_FALSE(folders.files.nativePath(path).has_value());
        CHECK_FALSE(folders.files.writeTextAtomic(path, "x"));
    }
    CHECK_FALSE(folders.files.nativePath(std::string_view("content:/a\0b", 12)).has_value());
    // An absolute path inside a mount is a path from its folder, not from the root of the disk.
    const std::string absolute = "content:/" + kay::toUtf8String(folders.scratch.path() / "secret.txt");
    CHECK_FALSE(folders.files.readText(absolute).has_value());
    CHECK(kay::readTextFile(folders.scratch.path() / "secret.txt") == "secret");
}

TEST_CASE("io::FileSystem: paths without a mount are refused, and so are folders that are not there")
{
    Folders folders;
    const ExpectedErrors quiet;
    CHECK_FALSE(folders.files.readText("a.txt").has_value());
    CHECK_FALSE(folders.files.readText("/a.txt").has_value());
    CHECK_FALSE(folders.files.readText("").has_value());
    CHECK_FALSE(folders.files.readText("content:a.txt").has_value());
    CHECK_FALSE(folders.files.readText("other:/a.txt").has_value());
    CHECK_FALSE(folders.files.readText("Content:/a.txt").has_value());

    CHECK_FALSE(folders.files.mount("other", folders.scratch.path() / "missing"));
    CHECK_FALSE(folders.files.mount("other", folders.content / "a.txt"));
    CHECK_FALSE(folders.files.info("other:/").has_value());
}

TEST_CASE("io::FileSystem::readRange: a piece of a file, and nothing beyond its end")
{
    const Folders folders;
    const auto text = [&folders](kay::u64 offset, kay::usize size) -> std::optional<std::string>
    {
        const std::optional<std::vector<std::byte>> bytes =
            folders.files.readRange("content:/a.txt", offset, size);
        return bytes ? std::optional(std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()))
                     : std::nullopt;
    };
    CHECK(text(0, 10) == "0123456789");
    CHECK(text(3, 4) == "3456");
    CHECK(text(9, 1) == "9");
    CHECK(text(10, 0) == "");

    const ExpectedErrors quiet;
    CHECK_FALSE(text(9, 2).has_value());
    CHECK_FALSE(text(11, 0).has_value());
    // Sizes that would wrap around, or take all the memory.
    CHECK_FALSE(text(1, ~kay::usize{0}).has_value());
    CHECK_FALSE(text(~kay::u64{0}, 2).has_value());
    CHECK_FALSE(folders.files.readRange("content:/missing.txt", 0, 1).has_value());
}

TEST_CASE("io::FileSystem: info and listDirectory say what is there")
{
    const Folders folders;
    const std::optional<FileInfo> file = folders.files.info("content:/a.txt");
    REQUIRE(file.has_value());
    CHECK_FALSE(file->isDirectory);
    CHECK(file->size == 10u);
    std::error_code error;
    CHECK(file->modified == std::filesystem::last_write_time(folders.content / "a.txt", error));
    const std::optional<FileInfo> folder = folders.files.info("content:/scenes");
    REQUIRE(folder.has_value());
    CHECK(folder->isDirectory);
    CHECK(folders.files.info("content:/").has_value());
    // Not an error: nothing is logged.
    CHECK_FALSE(folders.files.info("content:/missing.txt").has_value());
    CHECK_FALSE(folders.files.info("content:/missing/a.txt").has_value());

    Folders::write(folders.content / "Z.txt", "");
    Folders::write(folders.content / std::filesystem::path(u8"caffè.txt"), "");
    const std::optional<std::vector<DirectoryEntry>> entries = folders.files.listDirectory("content:/");
    REQUIRE(entries.has_value());
    REQUIRE(entries->size() == 4u);
    CHECK((*entries)[0].name == "Z.txt");
    CHECK((*entries)[1].name == "a.txt");
    CHECK((*entries)[2].name == reinterpret_cast<const char*>(u8"caffè.txt"));
    CHECK((*entries)[3].name == "scenes");
    CHECK((*entries)[3].isDirectory);
    CHECK_FALSE((*entries)[1].isDirectory);
    CHECK(folders.files.listDirectory("user:/")->empty());
    // The name reads the file back, whatever its letters.
    CHECK(folders.files.readText("content:/" + (*entries)[2].name) == "");

    const ExpectedErrors quiet;
    CHECK_FALSE(folders.files.listDirectory("content:/missing").has_value());
    CHECK_FALSE(folders.files.listDirectory("content:/a.txt").has_value());
}

TEST_CASE("io::FileSystem::writeFileAtomic: writes only where it may, and all at once")
{
    const Folders folders;
    REQUIRE(folders.files.writeTextAtomic("user:/settings.json", "first"));
    CHECK(folders.files.readText("user:/settings.json") == "first");
    REQUIRE(folders.files.writeTextAtomic("user:/settings.json", "2"));
    CHECK(folders.files.readText("user:/settings.json") == "2");
    // Nothing is left beside it.
    CHECK(folders.files.listDirectory("user:/")->size() == 1u);
    // The folders it needs.
    REQUIRE(folders.files.writeTextAtomic("user:/a/b/c.txt", "deep"));
    CHECK(folders.files.readText("user:/a/b/c.txt") == "deep");

    const ExpectedErrors quiet;
    CHECK_FALSE(folders.files.writeTextAtomic("content:/a.txt", "changed"));
    CHECK(folders.files.readText("content:/a.txt") == "0123456789");
    // A failure leaves what was there: here a folder stands where the temporary file goes.
    std::error_code error;
    REQUIRE(std::filesystem::create_directory(folders.user / "settings.json.tmp", error));
    CHECK_FALSE(folders.files.writeTextAtomic("user:/settings.json", "3"));
    CHECK(folders.files.readText("user:/settings.json") == "2");
    // A file cannot be a folder.
    CHECK_FALSE(folders.files.writeTextAtomic("user:/settings.json/inside", "4"));
}
