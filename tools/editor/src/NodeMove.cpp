// SPDX-License-Identifier: MIT
#include "NodeMove.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "kay/core/Assert.h"

namespace kay::editor
{
namespace
{

// A scale that gets to 0 never comes back: what the gizmo gives stops before.
constexpr f32 kMinScale = 0.001f;
// How far from the box of a mesh its origin is still its own, as a part of the longest side.
constexpr f32 kOriginMargin = 0.1f;

[[nodiscard]] math::Vec3 positionOf(const math::Mat4& matrix)
{
    return math::Vec3(matrix[3]);
}

[[nodiscard]] math::Vec3 transformed(const math::Mat4& matrix, const math::Vec3& point)
{
    return math::Vec3(matrix * math::Vec4(point, 1.0f));
}

[[nodiscard]] f32 atLeast(f32 scale)
{
    return std::abs(scale) < kMinScale ? std::copysign(kMinScale, scale) : scale;
}

} // namespace

math::Mat4 worldMatrix(const scene::Level& level, usize index)
{
    const scene::LevelNode& node = level.nodes[index];
    const math::Mat4 local = node.pose().matrix();
    const std::optional<usize> parent = node.parent != 0 ? scene::findNode(level, node.parent) : std::nullopt;
    return parent ? worldMatrix(level, *parent) * local : local;
}

math::Mat4 gizmoMatrix(const math::Mat4& world, MoveTool tool, const math::Aabb& bounds)
{
    math::Pose pose = math::poseFromMatrix(world);
    if (!bounds.isEmpty())
    {
        // Under the feet of a table it is still its own, and so it is a little aside.
        const math::Vec3 size = bounds.size();
        const math::Vec3 margin(kOriginMargin * std::max({size.x, size.y, size.z}));
        const bool inside = glm::all(glm::lessThanEqual(bounds.min - margin, math::Vec3(0.0f))) &&
                            glm::all(glm::greaterThanEqual(bounds.max + margin, math::Vec3(0.0f)));
        if (!inside)
        {
            pose.position = transformed(world, bounds.center());
        }
    }
    if (tool != MoveTool::Scale)
    {
        pose.scale = math::Vec3(1.0f);
    }
    return pose.matrix();
}

NodeMove::NodeMove(const scene::Level& level, std::span<const u32> nodes, MoveTool tool,
                   const math::Mat4& pivot)
    : m_tool(tool), m_pivot(pivot)
{
    m_nodes.reserve(nodes.size());
    for (const u32 id : nodes)
    {
        const std::optional<usize> index = scene::findNode(level, id);
        KAY_ASSERT(index.has_value());
        const scene::LevelNode& node = level.nodes[*index];
        Moved& moved = m_nodes.emplace_back();
        moved.node = id;
        moved.pose = node.pose();
        if (node.parent != 0)
        {
            moved.parentWorld = worldMatrix(level, *scene::findNode(level, node.parent));
        }
    }
}

std::vector<NodePose> NodeMove::posesAt(const math::Mat4& pivot) const
{
    const math::Pose before = math::poseFromMatrix(m_pivot);
    const math::Pose now = math::poseFromMatrix(pivot);
    const math::Quat turn = glm::normalize(now.rotation * glm::conjugate(before.rotation));
    const math::Vec3 factor = now.scale / before.scale;

    std::vector<NodePose> poses;
    poses.reserve(m_nodes.size());
    for (const Moved& moved : m_nodes)
    {
        NodePose& out = poses.emplace_back(NodePose{moved.node, moved.pose});
        const math::Vec3 world = transformed(moved.parentWorld, moved.pose.position);
        math::Vec3 goal = world; // of the node, in the world
        switch (m_tool)
        {
            case MoveTool::Translate:
                goal = world + (positionOf(pivot) - positionOf(m_pivot));
                break;
            case MoveTool::Rotate:
            {
                goal = before.position + turn * (world - before.position);
                // The same turn as the parent sees it.
                const math::Quat parent = math::poseFromMatrix(moved.parentWorld).rotation;
                out.pose.rotation =
                    glm::normalize(glm::conjugate(parent) * turn * parent * moved.pose.rotation);
                break;
            }
            case MoveTool::Scale:
            {
                // Farther from the gizmo, or nearer, along its axes.
                const math::Vec3 offset = glm::conjugate(before.rotation) * (world - before.position);
                goal = before.position + before.rotation * (offset * factor);
                const math::Vec3 scale = moved.pose.scale * factor;
                out.pose.scale = {atLeast(scale.x), atLeast(scale.y), atLeast(scale.z)};
                break;
            }
        }
        if (goal != world)
        {
            out.pose.position = transformed(glm::inverse(moved.parentWorld), goal);
        }
    }
    return poses;
}

} // namespace kay::editor
