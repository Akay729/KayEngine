// SPDX-License-Identifier: MIT
#include "OutlinerPanel.h"

#include <algorithm>
#include <unordered_map>

#include <imgui.h>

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

void OutlinerPanel::draw(const scene::Level& level)
{
    if (!ImGui::Begin(kWindowName))
    {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Search", m_filter.data(), m_filter.size());
    findRows(level, m_filter.data(), m_closed, m_rows);

    if (ImGui::BeginChild("Nodes"))
    {
        const f32 indent = ImGui::GetTreeNodeToLabelSpacing();
        // Only the rows in sight are drawn: a level has hundreds of nodes.
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_rows.size()));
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
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace kay::editor
