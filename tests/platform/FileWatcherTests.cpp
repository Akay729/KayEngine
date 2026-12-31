// SPDX-License-Identifier: MIT
// platform::FileWatcher: the changes of a folder, as a frame loop sees them.
#include <chrono>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/FileWatcher.h"

namespace
{

using kay::f64;
using kay::platform::FileWatcher;
using Paths = std::vector<std::string>;

// The longest a change may take to come out: generous, for slow machines and the sanitizers.
constexpr f64 kTimeoutSeconds = 30.0;

void write(const std::filesystem::path& path, std::string_view text)
{
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(text))));
}

void createFolder(const std::filesystem::path& path)
{
    std::error_code error;
    REQUIRE(std::filesystem::create_directories(path, error));
}

void moveTo(const std::filesystem::path& from, const std::filesystem::path& to)
{
    std::error_code error;
    std::filesystem::rename(from, to, error);
    REQUIRE_FALSE(error);
}

// What the next changes are, asking about once per millisecond.
[[nodiscard]] Paths nextChanges(FileWatcher& watcher)
{
    const kay::Stopwatch stopwatch;
    Paths changes;
    while (changes.empty() && stopwatch.elapsedSeconds() < kTimeoutSeconds)
    {
        for (const std::filesystem::path& path : watcher.update())
        {
            changes.push_back(path.generic_string());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return changes;
}

// True when nothing comes out for longer than it takes a change to do so.
[[nodiscard]] bool staysQuiet(FileWatcher& watcher)
{
    const kay::Stopwatch stopwatch;
    while (stopwatch.elapsedMilliseconds() < 2.0 * FileWatcher::kQuietMilliseconds)
    {
        if (!watcher.update().empty())
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

} // namespace

TEST_CASE("platform::FileWatcher: the files of a folder")
{
    const kay::tests::ScratchDirectory scratch("kay-watcher");
    const std::filesystem::path& folder = scratch.path();
    write(folder / "old.txt", "one");
    createFolder(folder / "textures");
    std::optional<FileWatcher> watcher = FileWatcher::create(folder);
    REQUIRE(watcher.has_value());
    CHECK(watcher->update().empty()); // what was there is not a change

    SUBCASE("a new one")
    {
        write(folder / "new.txt", "one");
        CHECK(nextChanges(*watcher) == Paths{"new.txt"});
        CHECK(staysQuiet(*watcher)); // once
    }
    SUBCASE("one that is written again, in a folder inside")
    {
        write(folder / "textures" / "wall.png", "one");
        CHECK(nextChanges(*watcher) == Paths{"textures/wall.png"});
        write(folder / "textures" / "wall.png", "two");
        CHECK(nextChanges(*watcher) == Paths{"textures/wall.png"});
    }
    SUBCASE("a rename has two names")
    {
        moveTo(folder / "old.txt", folder / "textures" / "renamed.txt");
        CHECK(nextChanges(*watcher) == Paths{"old.txt", "textures/renamed.txt"});
    }
    SUBCASE("one that is deleted")
    {
        std::error_code error;
        REQUIRE(std::filesystem::remove(folder / "old.txt", error));
        CHECK(nextChanges(*watcher) == Paths{"old.txt"});
    }
    SUBCASE("the changes of a save come out together")
    {
        // As an editor does: a copy of the old file, then a new one that takes its name.
        moveTo(folder / "old.txt", folder / "old.txt~");
        write(folder / "saving.tmp", "tw");
        CHECK(watcher->update().empty()); // too early
        write(folder / "saving.tmp", "two");
        moveTo(folder / "saving.tmp", folder / "old.txt");
        CHECK(nextChanges(*watcher) == Paths{"old.txt", "old.txt~", "saving.tmp"});
        CHECK(staysQuiet(*watcher));
    }
    SUBCASE("names that start with a dot do not count")
    {
        write(folder / ".old.txt.swp", "one");
        createFolder(folder / ".cooked");
        CHECK(staysQuiet(*watcher));
        write(folder / ".cooked" / "index.json", "{}");
        CHECK(staysQuiet(*watcher));
    }
    SUBCASE("something that never stops does not hide the rest")
    {
        write(folder / "new.txt", "one");
        const kay::Stopwatch stopwatch;
        bool found = false;
        while (!found && stopwatch.elapsedSeconds() < kTimeoutSeconds)
        {
            write(folder / "log.txt", "again");
            found = !watcher->update().empty();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(found);
        CHECK(stopwatch.elapsedMilliseconds() >= 0.9 * FileWatcher::kLongestMilliseconds);
    }
}

TEST_CASE("platform::FileWatcher: folders that come and go")
{
    const kay::tests::ScratchDirectory scratch("kay-watcher");
    const kay::tests::ScratchDirectory elsewhere("kay-watcher-elsewhere");
    const std::filesystem::path& folder = scratch.path();
    createFolder(folder / "textures" / "walls");
    write(folder / "textures" / "walls" / "red.png", "one");
    std::optional<FileWatcher> watcher = FileWatcher::create(folder);
    REQUIRE(watcher.has_value());

    SUBCASE("a new one, with what is inside")
    {
        createFolder(folder / "scenes" / "house");
        write(folder / "scenes" / "house" / "room.glb", "one");
        CHECK(nextChanges(*watcher) == Paths{"scenes/house/room.glb"});
        write(folder / "scenes" / "house" / "room.glb", "two");
        CHECK(nextChanges(*watcher) == Paths{"scenes/house/room.glb"});
    }
    SUBCASE("one that comes from elsewhere")
    {
        write(elsewhere.path() / "blue.png", "one");
        moveTo(elsewhere.path(), folder / "others");
        CHECK(nextChanges(*watcher) == Paths{"others/blue.png"});
        createFolder(elsewhere.path()); // for its destructor
    }
    SUBCASE("one with another name")
    {
        moveTo(folder / "textures", folder / "images");
        CHECK(nextChanges(*watcher) == Paths{"images/walls/red.png", "textures"});
        write(folder / "images" / "walls" / "red.png", "two");
        CHECK(nextChanges(*watcher) == Paths{"images/walls/red.png"});
    }
    SUBCASE("one that goes elsewhere")
    {
        moveTo(folder / "textures", elsewhere.path() / "textures");
        CHECK(nextChanges(*watcher) == Paths{"textures"});
        write(elsewhere.path() / "textures" / "walls" / "red.png", "two");
        CHECK(staysQuiet(*watcher));
    }
    SUBCASE("one that is deleted")
    {
        std::error_code error;
        std::filesystem::remove_all(folder / "textures", error);
        CHECK(nextChanges(*watcher) == Paths{"textures", "textures/walls", "textures/walls/red.png"});
        write(folder / "still.txt", "one");
        CHECK(nextChanges(*watcher) == Paths{"still.txt"});
    }
}

TEST_CASE("platform::FileWatcher: a folder that is not there")
{
    const kay::tests::ScratchDirectory scratch("kay-watcher");
    const kay::tests::ExpectedErrors expectedErrors;
    CHECK_FALSE(FileWatcher::create(scratch.path() / "missing").has_value());
    write(scratch.path() / "file.txt", "one");
    CHECK_FALSE(FileWatcher::create(scratch.path() / "file.txt").has_value());
}
