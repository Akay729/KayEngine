// SPDX-License-Identifier: MIT
#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "CommandHistory.h"
#include "EditorCommand.h"
#include "LevelEdits.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::editor::CommandHistory;
using kay::editor::EditorCommand;
using kay::math::Vec3;
using kay::scene::Level;
using kay::scene::LevelNode;

[[nodiscard]] Level readLevel(const char* name)
{
    const std::filesystem::path path =
        std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content" / "levels" / name;
    const std::optional<std::string> text = kay::readTextFile(path);
    REQUIRE(text.has_value());
    std::optional<Level> level = kay::scene::levelFromText(*text, name);
    REQUIRE(level.has_value());
    return std::move(*level);
}

[[nodiscard]] std::string textOf(const Level& level)
{
    std::optional<std::string> text = kay::scene::levelToText(level);
    REQUIRE(text.has_value());
    return std::move(*text);
}

[[nodiscard]] Level twoNodes()
{
    Level level;
    for (const u32 id : {1U, 2U})
    {
        LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.name = std::string(1, static_cast<char>('A' + id - 1));
    }
    return level;
}

// As the document does: the step, done and kept.
void perform(CommandHistory& history, Level& level, const std::function<void(Level&)>& edit,
             std::string mergeKey = {})
{
    Level next = level;
    edit(next);
    EditorCommand command("Edit", level, next, std::move(mergeKey));
    command.apply(level);
    CHECK((level == next));
    history.add(std::move(command));
}

void moveFirst(Level& level, f32 x)
{
    level.nodes[0].position.x = x;
}

} // namespace

TEST_CASE("editor::CommandHistory: all the steps taken back give the same file, and done again the other one")
{
    for (const char* const name : {"room.level.json", "test.level.json"})
    {
        CAPTURE(name);
        Level level = readLevel(name);
        const std::string original = textOf(level);
        CommandHistory history;
        const u32 first = level.nodes[3].id;
        const u32 second = level.nodes[level.nodes.size() / 2].id;
        const u32 last = level.nodes.back().id;

        // One of each kind: poses, fields, a light that comes and one that goes, new nodes, copies, nodes
        // that go with others, a model, nodes that are deleted.
        const std::vector<std::function<void(Level&)>> edits{
            [&](Level& next)
            {
                const kay::math::Pose pose{Vec3(0.1f, -2.7f, 1e-5f),
                                           glm::angleAxis(0.7f, Vec3(0.0f, 1.0f, 0.0f)), Vec3(1.1f)};
                kay::editor::setPoses(next, std::vector<kay::editor::NodePose>{{first, pose}, {last, pose}});
            },
            [&](Level& next) { next.nodes[0].name = "Another name"; },
            [&](Level& next) { next.nodes[1].light = kay::editor::makeLight(kay::assets::LightType::Spot); },
            [&](Level& next)
            {
                const auto lit = std::find_if(next.nodes.rbegin(), next.nodes.rend(),
                                              [](const LevelNode& node) { return node.light.has_value(); });
                REQUIRE(lit != next.nodes.rend());
                lit->light.reset();
            },
            [&](Level& next)
            {
                LevelNode node;
                node.name = "New";
                node.parent = second;
                kay::editor::addNode(next, node);
            },
            [&](Level& next) { kay::editor::duplicateNodes(next, std::vector<u32>{first, second}); },
            [&](Level& next) { CHECK(kay::editor::setParent(next, std::vector<u32>{first}, last)); },
            [&](Level& next) { kay::editor::addModel(next, {kay::Guid{1, 2}, "scenes/other.glb"}); },
            [&](Level& next) { kay::editor::removeNodes(next, std::vector<u32>{second}); },
        };
        for (const std::function<void(Level&)>& edit : edits)
        {
            perform(history, level, edit);
            CHECK(kay::scene::findProblem(level).empty());
        }
        CHECK(history.size() == edits.size());
        const std::string modified = textOf(level);
        CHECK(modified != original);

        while (history.undo(level))
        {
        }
        CHECK(textOf(level) == original);
        CHECK_FALSE(history.isModified());
        while (history.redo(level))
        {
        }
        CHECK(textOf(level) == modified);
        CHECK(history.isModified());
    }
}

TEST_CASE("editor::CommandHistory: the steps of one drag are one, and those of another are not")
{
    Level level = twoNodes();
    CommandHistory history;
    for (const f32 x : {1.0f, 2.0f, 3.0f})
    {
        perform(history, level, [x](Level& next) { moveFirst(next, x); }, "gizmo:1");
    }
    CHECK(history.size() == 1);
    perform(history, level, [](Level& next) { moveFirst(next, 4.0f); }, "gizmo:2");
    perform(history, level, [](Level& next) { moveFirst(next, 5.0f); });
    perform(history, level, [](Level& next) { moveFirst(next, 6.0f); });
    CHECK(history.size() == 4);

    for (const f32 x : {5.0f, 4.0f, 3.0f, 0.0f})
    {
        CHECK(history.undo(level));
        CHECK(level.nodes[0].position.x == x);
    }
    CHECK_FALSE(history.undo(level));
    CHECK(history.redo(level));
    CHECK(level.nodes[0].position.x == 3.0f);
}

TEST_CASE("editor::CommandHistory: a drag that ends where it began is nothing")
{
    Level level = twoNodes();
    CommandHistory history;
    perform(history, level, [](Level& next) { moveFirst(next, 1.0f); }, "gizmo:1");
    // Another node comes into the same drag.
    perform(history, level, [](Level& next) { next.nodes[1].position.y = 2.0f; }, "gizmo:1");
    CHECK(history.size() == 1);
    perform(history, level, [](Level& next) { moveFirst(next, 0.0f); }, "gizmo:1");
    CHECK(history.size() == 1);
    perform(history, level, [](Level& next) { next.nodes[1].position.y = 0.0f; }, "gizmo:1");
    CHECK(history.size() == 0);
    CHECK_FALSE(history.canUndo());
    CHECK_FALSE(history.isModified());
    perform(history, level, [](Level&) {}); // not even this
    CHECK(history.size() == 0);
}

TEST_CASE("editor::CommandHistory: something new forgets what was taken back")
{
    Level level = twoNodes();
    CommandHistory history;
    perform(history, level, [](Level& next) { moveFirst(next, 1.0f); });
    perform(history, level, [](Level& next) { moveFirst(next, 2.0f); });
    CHECK(history.undo(level));
    CHECK(history.canRedo());
    CHECK(history.redoName() == "Edit");
    perform(history, level, [](Level& next) { moveFirst(next, 7.0f); });
    CHECK_FALSE(history.canRedo());
    CHECK(history.redoName().empty());
    CHECK(history.size() == 2);
    CHECK(history.undo(level));
    CHECK(level.nodes[0].position.x == 1.0f);
}

TEST_CASE("editor::CommandHistory: it knows whether the file is the level")
{
    Level level = twoNodes();
    CommandHistory history;
    CHECK_FALSE(history.isModified());
    perform(history, level, [](Level& next) { moveFirst(next, 1.0f); }, "drag");
    CHECK(history.isModified());
    history.markSaved();
    CHECK_FALSE(history.isModified());
    // The same drag goes on, and what was saved stays a step of its own.
    perform(history, level, [](Level& next) { moveFirst(next, 2.0f); }, "drag");
    CHECK(history.size() == 2);
    CHECK(history.isModified());
    CHECK(history.undo(level));
    CHECK_FALSE(history.isModified());
    CHECK(history.undo(level));
    CHECK(history.isModified());
    // No step leads to the file any more.
    perform(history, level, [](Level& next) { moveFirst(next, 3.0f); });
    CHECK(history.isModified());
    CHECK(history.undo(level));
    CHECK(history.isModified());
}

TEST_CASE("editor::CommandHistory: the oldest steps leave when there is no more room")
{
    Level level = twoNodes();
    level.nodes[0].name.assign(1000, 'n');
    CommandHistory history(20'000);
    for (u32 i = 1; i <= 50; ++i)
    {
        perform(history, level, [i](Level& next) { moveFirst(next, static_cast<f32>(i)); });
    }
    CHECK(history.systemMemoryBytes() <= 20'000);
    CHECK(history.size() > 2);
    CHECK(history.size() < 20);
    const auto kept = static_cast<u32>(history.size());
    while (history.undo(level))
    {
    }
    CHECK(level.nodes[0].position.x == static_cast<f32>(50 - kept));
    CHECK(history.isModified()); // the file is from before

    // One alone stays, however large it is.
    CommandHistory small(10);
    perform(small, level, [](Level& next) { moveFirst(next, 100.0f); });
    CHECK(small.size() == 1);
}
