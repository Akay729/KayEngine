// SPDX-License-Identifier: MIT
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <doctest/doctest.h>

#include "OutlinerPanel.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace
{

using kay::u32;
using kay::editor::OutlinerPanel;
using kay::scene::Level;

// Lamp, with Bulb and Shade, which has Ring; and Table after it.
[[nodiscard]] Level sampleLevel()
{
    Level level;
    const auto add = [&level](u32 id, u32 parent, std::string_view name)
    {
        kay::scene::LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.parent = parent;
        node.name = name;
    };
    add(1, 0, "Lamp");
    add(2, 1, "Bulb");
    add(3, 0, "Table");
    add(4, 1, "Shade");
    add(5, 4, "Ring");
    return level;
}

// The rows as text: one letter of indentation for each level, the name, and + or - for a parent.
[[nodiscard]] std::string shown(const Level& level, std::string_view filter,
                                const std::unordered_set<u32>& closed)
{
    std::vector<OutlinerPanel::Row> rows;
    OutlinerPanel::findRows(level, filter, closed, rows);
    std::string text;
    for (const OutlinerPanel::Row& row : rows)
    {
        text += std::string(row.depth, '.') + level.nodes[row.index].name;
        text += row.hasChildren ? (row.open ? "- " : "+ ") : " ";
    }
    return text;
}

} // namespace

TEST_CASE("editor::OutlinerPanel: the children come after their parent unless it is closed")
{
    const Level level = sampleLevel();
    CHECK(shown(level, "", {}) == "Lamp- .Bulb .Shade- ..Ring Table ");
    CHECK(shown(level, "", {4}) == "Lamp- .Bulb .Shade+ Table ");
    CHECK(shown(level, "", {1, 4}) == "Lamp+ Table ");
    CHECK(shown({}, "", {}).empty());
}

TEST_CASE("editor::OutlinerPanel: the search finds a part of the name in closed parents too")
{
    const Level level = sampleLevel();
    CHECK(shown(level, "B", {1}) == "Bulb Table ");
    CHECK(shown(level, "ring", {}) == "Ring ");
    CHECK(shown(level, "nothing", {}).empty());
}
