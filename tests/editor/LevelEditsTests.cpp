// SPDX-License-Identifier: MIT
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "LevelEdits.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::scene::Level;
using kay::scene::LevelNode;

// 1 with 2 and 4 below it, 3 below 2; 5 alone. Each one is moved, turned and scaled.
[[nodiscard]] Level family()
{
    Level level;
    const auto add = [&level](u32 id, u32 parent)
    {
        LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.parent = parent;
        node.name = std::string(1, static_cast<char>('A' + id - 1));
        node.position = Vec3(static_cast<f32>(id), 0.5f, -1.0f);
        node.rotation = glm::angleAxis(0.3f * static_cast<f32>(id), glm::normalize(Vec3(0.2f, 1.0f, 0.1f)));
        node.scale = Vec3(1.0f + 0.1f * static_cast<f32>(id));
    };
    add(1, 0);
    add(2, 1);
    add(3, 2);
    add(4, 1);
    add(5, 0);
    return level;
}

[[nodiscard]] std::vector<u32> idsOf(const Level& level)
{
    std::vector<u32> ids;
    for (const LevelNode& node : level.nodes)
    {
        ids.push_back(node.id);
    }
    return ids;
}

[[nodiscard]] Mat4 worldOf(const Level& level, u32 id)
{
    return kay::editor::worldMatrix(level, *kay::scene::findNode(level, id));
}

[[nodiscard]] bool isNear(const Mat4& a, const Mat4& b)
{
    f32 most = 0.0f;
    for (int column = 0; column < 4; ++column)
    {
        most = std::max(most, glm::length(a[column] - b[column]));
    }
    return most < 1e-4f;
}

} // namespace

TEST_CASE("editor::removeNodes: what is below goes too")
{
    Level level = family();
    kay::editor::removeNodes(level, std::vector<u32>{2, 99});
    CHECK(idsOf(level) == std::vector<u32>{1, 4, 5});
    kay::editor::removeNodes(level, std::vector<u32>{1});
    CHECK(idsOf(level) == std::vector<u32>{5});
}

TEST_CASE("editor::duplicateNodes: a copy has copies of what is below")
{
    Level level = family();
    const std::vector<u32> copies = kay::editor::duplicateNodes(level, std::vector<u32>{2, 5});
    CHECK(copies == std::vector<u32>{6, 8});
    CHECK(idsOf(level) == std::vector<u32>{1, 2, 3, 4, 5, 6, 7, 8});
    CHECK(kay::scene::findProblem(level).empty());
    CHECK(level.nodes[5].parent == 1); // beside the original
    CHECK(level.nodes[6].parent == 6); // below its copy
    CHECK(level.nodes[6].name == "C");
    CHECK(level.nodes[7].parent == 0);
    CHECK(isNear(worldOf(level, 7), worldOf(level, 3)));
}

TEST_CASE("editor::setParent: the nodes stay where they are in the world")
{
    const Level before = family();
    Level level = before;
    // Under one that comes later: the order changes, with what is below.
    REQUIRE(kay::editor::setParent(level, std::vector<u32>{2}, 5));
    CHECK(idsOf(level) == std::vector<u32>{1, 4, 5, 2, 3});
    CHECK(kay::scene::findProblem(level).empty());
    for (const u32 id : {1U, 2U, 3U, 4U, 5U})
    {
        CAPTURE(id);
        CHECK(isNear(worldOf(level, id), worldOf(before, id)));
    }
    // Under nothing.
    REQUIRE(kay::editor::setParent(level, std::vector<u32>{3, 4}, 0));
    CHECK(kay::scene::findProblem(level).empty());
    CHECK(level.nodes[*kay::scene::findNode(level, 3)].parent == 0);
    CHECK(isNear(worldOf(level, 3), worldOf(before, 3)));
    CHECK(isNear(worldOf(level, 4), worldOf(before, 4)));
}

TEST_CASE("editor::setParent: nothing goes with itself or with what is below it")
{
    Level level = family();
    CHECK_FALSE(kay::editor::setParent(level, std::vector<u32>{1}, 1));
    CHECK_FALSE(kay::editor::setParent(level, std::vector<u32>{1}, 3));
    CHECK_FALSE(kay::editor::setParent(level, std::vector<u32>{1}, 42));
    CHECK((level == family()));
    // Where it is already, not a digit changes.
    CHECK(kay::editor::setParent(level, std::vector<u32>{2, 4}, 1));
    CHECK((level == family()));
}

TEST_CASE("editor::addModel: a model is there once")
{
    Level level;
    kay::editor::addModel(level, {kay::Guid{1, 1}, "scenes/a.glb"});
    kay::editor::addModel(level, {kay::Guid{2, 2}, "scenes/b.glb"});
    kay::editor::addModel(level, {kay::Guid{1, 1}, "scenes/a.glb"});
    CHECK(level.models.size() == 2);
}
