// SPDX-License-Identifier: MIT
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include <doctest/doctest.h>

#include "EditorDocument.h"
#include "EditorPreferences.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"

namespace
{

using kay::u32;
using kay::editor::EditorDocument;
using kay::editor::EditorPreferences;

// The levels of the repository, as people keep them.
[[nodiscard]] std::filesystem::path levelFolder()
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content" / "levels";
}

} // namespace

TEST_CASE("editor::EditorDocument: a level that is opened and saved is the same file")
{
    const kay::tests::ScratchDirectory scratch;
    for (const char* const name : {"room", "test"})
    {
        CAPTURE(name);
        const std::filesystem::path original = levelFolder() / (std::string(name) + ".level.json");
        EditorDocument document;
        REQUIRE(document.open(original));
        CHECK(document.name() == name);
        CHECK(document.file() == original);
        CHECK_FALSE(document.level().nodes.empty());

        // Another name, without the suffix, which is added.
        const std::filesystem::path copy = scratch.path() / name;
        REQUIRE(document.saveAs(copy));
        CHECK(document.file() == scratch.path() / (std::string(name) + ".level.json"));
        CHECK((kay::readBinaryFile(document.file()) == kay::readBinaryFile(original)));
        REQUIRE(document.save());
        CHECK((kay::readBinaryFile(document.file()) == kay::readBinaryFile(original)));
    }
}

TEST_CASE("editor::EditorDocument: a new level is empty and without a file")
{
    EditorDocument document;
    REQUIRE(document.open(levelFolder() / "room.level.json"));
    const u32 generation = document.generation();
    document.create();
    CHECK(document.generation() != generation);
    CHECK_FALSE(document.hasFile());
    CHECK(document.name() == "Untitled");
    CHECK(document.level().nodes.empty());
}

TEST_CASE("editor::EditorDocument: a file that is not a level leaves the one that is open")
{
    const kay::tests::ScratchDirectory scratch;
    EditorDocument document;
    REQUIRE(document.open(levelFolder() / "room.level.json"));
    const kay::scene::Level before = document.level();
    const u32 generation = document.generation();

    const std::filesystem::path wrong = scratch.path() / "wrong.level.json";
    const std::string text = "{ \"$type\": \"scene.Level\", \"$version\": 1, \"nodes\": 3 }";
    REQUIRE(kay::writeBinaryFile(wrong, std::as_bytes(std::span(text))));
    {
        const kay::tests::ExpectedErrors expected;
        CHECK_FALSE(document.open(wrong));
        CHECK_FALSE(document.open(scratch.path() / "nothing.level.json"));
        CHECK_FALSE(document.saveAs(scratch.path() / "no folder" / "level"));
    }
    CHECK((document.level() == before));
    CHECK(document.generation() == generation);
    CHECK(document.name() == "room");
}

TEST_CASE("editor::EditorPreferences: they come back from the file, and a wrong one is ignored")
{
    const kay::tests::ScratchDirectory scratch;
    kay::io::FileSystem files;
    REQUIRE(files.mount("user", scratch.path(), kay::io::MountAccess::ReadWrite));
    constexpr const char* kPath = "user:/editor.json";
    CHECK(kay::editor::loadPreferences(files, kPath).lastLevel.empty());

    EditorPreferences preferences;
    preferences.lastLevel = "/levels/camera \xC3\xA8.level.json";
    REQUIRE(kay::editor::savePreferences(files, kPath, preferences));
    CHECK(kay::editor::loadPreferences(files, kPath).lastLevel == preferences.lastLevel);

    REQUIRE(files.writeTextAtomic(kPath, "not JSON"));
    const kay::tests::ExpectedErrors expected;
    CHECK(kay::editor::loadPreferences(files, kPath).lastLevel.empty());
}
