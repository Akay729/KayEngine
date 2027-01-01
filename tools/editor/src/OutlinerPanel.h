// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

class Selection;

// The window with the nodes of the level as a tree, and a line to look for a name in them: then the nodes
// that have it are one under the other, out of the tree. A click chooses a node, with Ctrl it adds it or
// takes it away, with Shift it chooses all the rows from the active one to it.
class OutlinerPanel
{
public:
    static constexpr const char* kWindowName = "Outliner";

    // A node that is in sight: not one inside a closed parent.
    struct Row
    {
        u32 index = 0; // in level.nodes
        u32 depth = 0;
        bool hasChildren = false;
        bool open = false;
    };

    // Nodes that the user has dropped on another one, or under all of them, to go with it.
    struct Drop
    {
        std::vector<u32> nodes;
        u32 parent = 0;
    };

    // What is chosen elsewhere comes in sight. nullopt when the user has dropped nothing in this frame.
    [[nodiscard]] std::optional<Drop> draw(const scene::Level& level, Selection& selection);

    // The rows, from the top: what draw shows. `closed` has the ids of the nodes whose children are not in
    // sight.
    static void findRows(const scene::Level& level, std::string_view filter,
                         const std::unordered_set<u32>& closed, std::vector<Row>& rows);

private:
    void click(const scene::Level& level, usize row, Selection& selection) const;
    void openParents(const scene::Level& level, u32 node);
    // For the last item of ImGui: what is dropped there goes with `parent`.
    static void receiveDrop(const scene::Level& level, const Selection& selection, u32 parent,
                            std::optional<Drop>& drop);

    std::array<char, 128> m_filter{};
    std::unordered_set<u32> m_closed;
    std::vector<Row> m_rows; // working memory of draw
    u32 m_shownActive = 0;   // the active node when the last frame ended
    u32 m_pressedRow = 0;    // the node on which the button went down
};

// What a node is, for people: "mesh", "light", "start" or "empty".
[[nodiscard]] const char* kindOf(const scene::LevelNode& node);
// Whether `text` contains `part`, upper and lower case being the same for the letters of ASCII.
[[nodiscard]] bool containsIgnoringCase(std::string_view text, std::string_view part);

} // namespace kay::editor
