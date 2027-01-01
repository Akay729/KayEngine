// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <utility>
#include <vector>

#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// The nodes of the level that are chosen, by id, in the order in which they were. The last one is the active
// one: the gizmo is on it, and the inspector shows it.
class Selection
{
public:
    [[nodiscard]] bool isEmpty() const { return m_nodes.empty(); }
    [[nodiscard]] std::span<const u32> nodes() const { return m_nodes; }
    [[nodiscard]] bool contains(u32 node) const;
    // 0 when nothing is chosen.
    [[nodiscard]] u32 active() const { return m_nodes.empty() ? 0 : m_nodes.back(); }

    void clear() { m_nodes.clear(); }
    // That one alone.
    void set(u32 node);
    void set(std::vector<u32> nodes) { m_nodes = std::move(nodes); }
    // Adds it, as the active one, or takes it away.
    void toggle(u32 node);
    // Forgets those that are not in the level any more.
    void keepOnly(const scene::Level& level);

    // Without those whose parent, or a parent of its, is chosen too, which go where that one goes. In the
    // order of the level.
    [[nodiscard]] std::vector<u32> roots(const scene::Level& level) const;

private:
    std::vector<u32> m_nodes;
};

} // namespace kay::editor
