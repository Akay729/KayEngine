// SPDX-License-Identifier: MIT
#include "LevelEdits.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "kay/math/Math.h"
#include "kay/math/Pose.h"

namespace kay::editor
{
namespace
{

// `nodes` and all that is below them.
[[nodiscard]] std::unordered_set<u32> withChildren(const scene::Level& level, std::span<const u32> nodes)
{
    std::unordered_set<u32> all(nodes.begin(), nodes.end());
    for (const scene::LevelNode& node : level.nodes) // the parents come first
    {
        if (node.parent != 0 && all.contains(node.parent))
        {
            all.insert(node.id);
        }
    }
    return all;
}

} // namespace

void setPoses(scene::Level& level, std::span<const NodePose> poses)
{
    for (const NodePose& moved : poses)
    {
        if (const std::optional<usize> index = scene::findNode(level, moved.node))
        {
            level.nodes[*index].setPose(moved.pose);
        }
    }
}

u32 addNode(scene::Level& level, scene::LevelNode node)
{
    node.id = scene::unusedId(level);
    return level.nodes.emplace_back(std::move(node)).id;
}

assets::Light makeLight(assets::LightType type)
{
    assets::Light light;
    light.type = type;
    // A bulb of 800 lumens, or a dim sun.
    light.intensity = type == assets::LightType::Directional ? 100.0f : 64.0f;
    return light;
}

void removeNodes(scene::Level& level, std::span<const u32> nodes)
{
    const std::unordered_set<u32> removed = withChildren(level, nodes);
    std::erase_if(level.nodes,
                  [&removed](const scene::LevelNode& node) { return removed.contains(node.id); });
}

std::vector<u32> duplicateNodes(scene::Level& level, std::span<const u32> nodes)
{
    const std::unordered_set<u32> copied = withChildren(level, nodes);
    std::unordered_map<u32, u32> copies; // the id of the copy of each node
    const usize count = level.nodes.size();
    for (usize i = 0; i < count; ++i)
    {
        if (!copied.contains(level.nodes[i].id))
        {
            continue;
        }
        scene::LevelNode copy = level.nodes[i];
        if (const auto parent = copies.find(copy.parent); parent != copies.end())
        {
            copy.parent = parent->second;
        }
        copies.emplace(level.nodes[i].id, addNode(level, std::move(copy)));
    }
    std::vector<u32> result;
    for (const u32 node : nodes)
    {
        if (const auto copy = copies.find(node); copy != copies.end())
        {
            result.push_back(copy->second);
        }
    }
    return result;
}

bool setParent(scene::Level& level, std::span<const u32> nodes, u32 parent)
{
    const std::unordered_set<u32> moved = withChildren(level, nodes);
    const std::optional<usize> parentIndex = scene::findNode(level, parent);
    if (moved.contains(parent) || (parent != 0 && !parentIndex))
    {
        return false;
    }
    const math::Mat4 parentWorld = parentIndex ? worldMatrix(level, *parentIndex) : math::Mat4(1.0f);
    bool inOrder = true;
    for (const u32 id : nodes)
    {
        const std::optional<usize> index = scene::findNode(level, id);
        if (!index || level.nodes[*index].parent == parent)
        {
            continue;
        }
        const math::Mat4 world = worldMatrix(level, *index);
        scene::LevelNode& node = level.nodes[*index];
        // Without a multiplication by the identity, which would change the last digits.
        node.setPose(math::poseFromMatrix(parent == 0 ? world : glm::inverse(parentWorld) * world));
        node.parent = parent;
        inOrder = inOrder && (!parentIndex || *parentIndex < *index);
    }
    if (!inOrder)
    {
        // The parents come before their children: what has moved goes after all the rest, in its order.
        std::stable_partition(level.nodes.begin(), level.nodes.end(),
                              [&moved](const scene::LevelNode& node) { return !moved.contains(node.id); });
    }
    return true;
}

void addModel(scene::Level& level, const scene::LevelModel& model)
{
    if (std::ranges::find(level.models, model.guid, &scene::LevelModel::guid) == level.models.end())
    {
        level.models.push_back(model);
    }
}

} // namespace kay::editor
