// SPDX-License-Identifier: MIT
#include "Selection.h"

#include <algorithm>
#include <unordered_set>

namespace kay::editor
{

bool Selection::contains(u32 node) const
{
    return std::ranges::find(m_nodes, node) != m_nodes.end();
}

void Selection::set(u32 node)
{
    m_nodes.assign(1, node);
}

void Selection::toggle(u32 node)
{
    if (std::erase(m_nodes, node) == 0)
    {
        m_nodes.push_back(node);
    }
}

void Selection::keepOnly(const scene::Level& level)
{
    std::erase_if(m_nodes, [&level](u32 node) { return !scene::findNode(level, node); });
}

std::vector<u32> Selection::roots(const scene::Level& level) const
{
    std::vector<u32> roots;
    std::unordered_set<u32> carried;                 // the chosen ones and all that is below them
    for (const scene::LevelNode& node : level.nodes) // the parents come first
    {
        const bool withParent = carried.contains(node.parent);
        if (!withParent && contains(node.id))
        {
            roots.push_back(node.id);
        }
        if (withParent || contains(node.id))
        {
            carried.insert(node.id);
        }
    }
    return roots;
}

} // namespace kay::editor
