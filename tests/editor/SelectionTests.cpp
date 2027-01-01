// SPDX-License-Identifier: MIT
#include <vector>

#include <doctest/doctest.h>

#include "Selection.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace
{

using kay::u32;
using kay::editor::Selection;

// 1 with 2 and 4 below it, 3 below 2; 5 alone.
[[nodiscard]] kay::scene::Level family()
{
    kay::scene::Level level;
    const auto add = [&level](u32 id, u32 parent)
    {
        kay::scene::LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.parent = parent;
    };
    add(1, 0);
    add(2, 1);
    add(3, 2);
    add(4, 1);
    add(5, 0);
    return level;
}

} // namespace

TEST_CASE("editor::Selection: the last node chosen is the active one")
{
    Selection selection;
    CHECK(selection.isEmpty());
    CHECK(selection.active() == 0);
    selection.toggle(3);
    selection.toggle(5);
    CHECK(selection.active() == 5);
    CHECK(selection.contains(3));
    selection.toggle(5);
    CHECK(selection.active() == 3);
    CHECK_FALSE(selection.contains(5));
    selection.set(1);
    CHECK(selection.nodes().size() == 1);
    CHECK(selection.active() == 1);
    selection.clear();
    CHECK(selection.isEmpty());
}

TEST_CASE("editor::Selection: a node below another that is chosen is not a root")
{
    const kay::scene::Level level = family();
    Selection selection;
    selection.set(std::vector<u32>{5, 3, 2});
    CHECK(selection.roots(level) == std::vector<u32>{2, 5});
    // Not even with a node that is not chosen in between.
    selection.set(std::vector<u32>{3, 1});
    CHECK(selection.roots(level) == std::vector<u32>{1});
    selection.set(std::vector<u32>{4, 3});
    CHECK(selection.roots(level) == std::vector<u32>{3, 4});
}

TEST_CASE("editor::Selection: it forgets the nodes that are not there any more")
{
    kay::scene::Level level = family();
    Selection selection;
    selection.set(std::vector<u32>{1, 5, 3});
    level.nodes.erase(level.nodes.begin() + 2); // 3
    selection.keepOnly(level);
    CHECK(selection.active() == 5);
    CHECK(selection.nodes().size() == 2);
}
