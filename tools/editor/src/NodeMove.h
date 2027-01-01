// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// What the gizmo does.
enum class MoveTool : u8
{
    Translate,
    Rotate,
    Scale,
};

struct NodePose
{
    u32 node = 0; // the id
    math::Pose pose;
};

// Nodes that somebody is moving together, from when the gizmo is taken to when it is let go: each new place
// of the gizmo gives the poses that the nodes have with it, starting every time from those of the beginning.
// Only what the tool changes changes: a node that is moved keeps the rotation and the scale that it has in
// the level, to the last digit.
class NodeMove
{
public:
    // `nodes` of `level`, none of which is below another (Selection::roots), with the gizmo in `pivot`.
    NodeMove(const scene::Level& level, std::span<const u32> nodes, MoveTool tool, const math::Mat4& pivot);

    // With the gizmo in `pivot`.
    [[nodiscard]] std::vector<NodePose> posesAt(const math::Mat4& pivot) const;

private:
    struct Moved
    {
        u32 node = 0;
        math::Pose pose;              // in the level, at the beginning
        math::Mat4 parentWorld{1.0f}; // the identity without one
    };

    MoveTool m_tool;
    math::Mat4 m_pivot;
    std::vector<Moved> m_nodes;
};

// Where a node is in the world: its pose carried by those of its parents. `index` is its place in
// level.nodes.
[[nodiscard]] math::Mat4 worldMatrix(const scene::Level& level, usize index);
// The place of the gizmo for a node that is in `world`: on its origin, without its scale, but for the tool
// that changes it. With a mesh, whose box is `bounds` in its own space, the origin can be far from what one
// sees, and there the gizmo is in the middle of the mesh.
[[nodiscard]] math::Mat4 gizmoMatrix(const math::Mat4& world, MoveTool tool, const math::Aabb& bounds = {});

} // namespace kay::editor
