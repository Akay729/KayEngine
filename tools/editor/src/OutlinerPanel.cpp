// SPDX-License-Identifier: MIT
#include "OutlinerPanel.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <utility>

#include <imgui.h>

#include "Selection.h"

namespace kay::editor
{
namespace
{

// Whether `text` contains `part`, upper and lower case being the same for the letters of ASCII.
[[nodiscard]] bool containsIgnoringCase(std::string_view text, std::string_view part)
{
    const auto lower = [](char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    return !std::ranges::search(text, part, {}, lower, lower).empty() || part.empty();
}

} // namespace

const char* kindOf(const scene::LevelNode& node)
{
    if (node.light)
    {
        return "light";
    }
    if (node.mesh.isValid())
    {
        return "mesh";
    }
    return node.start ? "start" : "empty";
}

void OutlinerPanel::findRows(const scene::Level& level, std::string_view filter,
                             const std::unordered_set<u32>& closed, std::vector<Row>& rows)
{
    rows.clear();
    if (!filter.empty())
    {
        for (u32 i = 0; i < level.nodes.size(); ++i)
        {
            if (containsIgnoringCase(level.nodes[i].name, filter))
            {
                rows.push_back({i, 0, false, false});
            }
        }
        return;
    }
    // The children of each node, in the order of the level, as the nodes without a parent are.
    std::unordered_map<u32, std::vector<u32>> children;
    for (u32 i = 0; i < level.nodes.size(); ++i)
    {
        children[level.nodes[i].parent].push_back(i);
    }
    std::vector<Row> waiting; // the next one at the end
    const auto addChildren = [&children, &closed, &waiting, &level](u32 id, u32 depth)
    {
        const auto found = children.find(id);
        if (found == children.end())
        {
            return;
        }
        for (auto child = found->second.rbegin(); child != found->second.rend(); ++child)
        {
            const u32 childId = level.nodes[*child].id;
            waiting.push_back({*child, depth, children.contains(childId), !closed.contains(childId)});
        }
    };
    addChildren(0, 0);
    while (!waiting.empty())
    {
        const Row row = waiting.back();
        waiting.pop_back();
        rows.push_back(row);
        if (row.hasChildren && row.open)
        {
            addChildren(level.nodes[row.index].id, row.depth + 1);
        }
    }
}

void OutlinerPanel::openParents(const scene::Level& level, u32 node)
{
    std::optional<usize> index = scene::findNode(level, node);
    while (index && level.nodes[*index].parent != 0)
    {
        m_closed.erase(level.nodes[*index].parent);
        index = scene::findNode(level, level.nodes[*index].parent);
    }
}

void OutlinerPanel::click(const scene::Level& level, usize row, Selection& selection) const
{
    const auto idOf = [&](usize index)
    {
        return level.nodes[m_rows[index].index].id;
    };
    const u32 clicked = idOf(row);
    if (ImGui::GetIO().KeyCtrl)
    {
        selection.toggle(clicked);
        return;
    }
    usize active = row;
    if (ImGui::GetIO().KeyShift)
    {
        for (usize i = 0; i < m_rows.size(); ++i)
        {
            active = idOf(i) == selection.active() ? i : active;
        }
    }
    // The active one stays so: another click with Shift starts from it again.
    std::vector<u32> chosen;
    for (usize i = std::min(active, row); i <= std::max(active, row); ++i)
    {
        if (i != active)
        {
            chosen.push_back(idOf(i));
        }
    }
    chosen.push_back(idOf(active));
    selection.set(std::move(chosen));
}

void OutlinerPanel::draw(const scene::Level& level, Selection& selection)
{
    if (!ImGui::Begin(kWindowName))
    {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Search", m_filter.data(), m_filter.size());
    const bool reveal = selection.active() != m_shownActive && selection.active() != 0;
    if (reveal)
    {
        openParents(level, selection.active());
    }
    findRows(level, m_filter.data(), m_closed, m_rows);

    if (ImGui::BeginChild("Nodes"))
    {
        int revealed = -1;
        for (usize i = 0; reveal && i < m_rows.size(); ++i)
        {
            revealed = level.nodes[m_rows[i].index].id == selection.active() ? static_cast<int>(i) : revealed;
        }
        std::optional<usize> clicked;
        const f32 indent = ImGui::GetTreeNodeToLabelSpacing();
        // Only the rows in sight are drawn: a level has hundreds of nodes.
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_rows.size()));
        if (revealed >= 0)
        {
            clipper.IncludeItemByIndex(revealed);
        }
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const Row& row = m_rows[static_cast<usize>(i)];
                const scene::LevelNode& node = level.nodes[row.index];
                ImGui::PushID(static_cast<int>(node.id));
                const f32 right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
                const f32 shift = static_cast<f32>(row.depth) * indent;
                if (shift > 0.0f)
                {
                    ImGui::Indent(shift);
                }
                ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen |
                                           ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
                if (!row.hasChildren)
                {
                    flags |= ImGuiTreeNodeFlags_Leaf;
                }
                if (selection.contains(node.id))
                {
                    flags |= ImGuiTreeNodeFlags_Selected;
                }
                ImGui::SetNextItemOpen(row.open);
                const bool open = ImGui::TreeNodeEx("##node", flags, "%s",
                                                    node.name.empty() ? "(no name)" : node.name.c_str());
                if (row.hasChildren && open != row.open)
                {
                    if (open)
                    {
                        m_closed.erase(node.id);
                    }
                    else
                    {
                        m_closed.insert(node.id);
                    }
                }
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
                {
                    clicked = static_cast<usize>(i);
                }
                if (i == revealed && !ImGui::IsItemVisible())
                {
                    ImGui::SetScrollHereY();
                }
                const char* const kind = kindOf(node);
                ImGui::SameLine(right - ImGui::CalcTextSize(kind).x);
                ImGui::TextDisabled("%s", kind);
                if (shift > 0.0f)
                {
                    ImGui::Unindent(shift);
                }
                ImGui::PopID();
            }
        }
        if (clicked)
        {
            click(level, *clicked, selection);
        }
    }
    ImGui::EndChild();
    m_shownActive = selection.active();
    ImGui::End();
}

} // namespace kay::editor
