// SPDX-License-Identifier: MIT
#include <array>
#include <vector>

#include <doctest/doctest.h>

#include "NodeMove.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/scene/Level.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::editor::gizmoMatrix;
using kay::editor::MoveTool;
using kay::editor::NodeMove;
using kay::editor::NodePose;
using kay::editor::worldMatrix;
using kay::math::Mat4;
using kay::math::Pose;
using kay::math::Quat;
using kay::math::Vec3;

const Vec3 kUp(0.0f, 1.0f, 0.0f);

[[nodiscard]] Quat turned(f32 degrees, const Vec3& axis)
{
    return glm::angleAxis(kay::math::radians(degrees), glm::normalize(axis));
}

// A parent that is moved, turned and scaled, a child in it, and a node on its own.
[[nodiscard]] kay::scene::Level example()
{
    kay::scene::Level level;
    const auto add = [&level](u32 id, u32 parent, const Pose& pose)
    {
        kay::scene::LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.parent = parent;
        node.setPose(pose);
    };
    add(1, 0, {Vec3(3.0f, 1.0f, -2.0f), turned(90.0f, kUp), Vec3(2.0f)});
    add(2, 1, {Vec3(0.5f, 0.0f, 1.0f), turned(30.0f, Vec3(1.0f, 1.0f, 0.0f)), Vec3(1.0f, 0.5f, 1.0f)});
    add(3, 0, {Vec3(-1.0f, 0.1f, 4.0f), turned(20.0f, Vec3(0.3f, 1.0f, 0.2f)), Vec3(1.0f, 2.0f, 3.0f)});
    return level;
}

void place(kay::scene::Level& level, const std::vector<NodePose>& poses)
{
    for (const NodePose& moved : poses)
    {
        level.nodes[*kay::scene::findNode(level, moved.node)].setPose(moved.pose);
    }
}

[[nodiscard]] bool isNear(const Vec3& a, const Vec3& b)
{
    return glm::length(a - b) < 1e-4f;
}

[[nodiscard]] bool isNear(const Mat4& a, const Mat4& b)
{
    f32 most = 0.0f;
    for (int column = 0; column < 4; ++column)
    {
        most = std::max(most, glm::length(a[column] - b[column]));
    }
    return most < 1e-4f;
}

} // namespace

TEST_CASE("editor::NodeMove: a movement changes only the positions")
{
    const kay::scene::Level level = example();
    const std::array<u32, 2> nodes{2, 3};
    const Mat4 pivot = gizmoMatrix(worldMatrix(level, 2), MoveTool::Translate);
    const NodeMove move(level, nodes, MoveTool::Translate, pivot);
    Mat4 there = pivot;
    there[3] += kay::math::Vec4(0.5f, -0.25f, 2.0f, 0.0f);

    kay::scene::Level moved = level;
    place(moved, move.posesAt(there));
    for (const usize index : {usize{1}, usize{2}})
    {
        CAPTURE(index);
        CHECK(isNear(Vec3(worldMatrix(moved, index)[3]),
                     Vec3(worldMatrix(level, index)[3]) + Vec3(0.5f, -0.25f, 2.0f)));
        CHECK((moved.nodes[index].rotation == level.nodes[index].rotation)); // to the last bit
        CHECK((moved.nodes[index].scale == level.nodes[index].scale));
    }
    CHECK((moved.nodes[0] == level.nodes[0]));

    // Back where it was, the level is the one of before.
    place(moved, move.posesAt(pivot));
    CHECK((moved == level));
}

TEST_CASE("editor::NodeMove: a rotation is around the gizmo, also inside a parent")
{
    const kay::scene::Level level = example();
    const std::array<u32, 2> nodes{2, 3};
    const Mat4 pivot = gizmoMatrix(worldMatrix(level, 1), MoveTool::Rotate);
    const NodeMove move(level, nodes, MoveTool::Rotate, pivot);
    const Vec3 center(pivot[3]);
    const Quat turn = turned(40.0f, Vec3(0.2f, 1.0f, 0.0f));
    Mat4 there = glm::mat4_cast(turn) * pivot;
    there[3] = pivot[3];

    kay::scene::Level moved = level;
    place(moved, move.posesAt(there));
    // The world of each node turns as a whole around the gizmo.
    Mat4 around = glm::mat4_cast(turn);
    around[3] = kay::math::Vec4(center - turn * center, 1.0f);
    for (const usize index : {usize{1}, usize{2}})
    {
        CAPTURE(index);
        CHECK(isNear(worldMatrix(moved, index), around * worldMatrix(level, index)));
        CHECK((moved.nodes[index].scale == level.nodes[index].scale));
    }
    // The gizmo is on this one, which stays there.
    CHECK(isNear(moved.nodes[1].position, level.nodes[1].position));
}

TEST_CASE("editor::NodeMove: a scale goes along the axes of the node and never gets to zero")
{
    const kay::scene::Level level = example();
    const std::array<u32, 1> nodes{3};
    const Mat4 pivot = gizmoMatrix(worldMatrix(level, 2), MoveTool::Scale);
    const NodeMove move(level, nodes, MoveTool::Scale, pivot);
    const auto scaled = [&pivot](const Vec3& factor)
    {
        Mat4 there = pivot;
        for (int axis = 0; axis < 3; ++axis)
        {
            there[axis] *= factor[axis];
        }
        return there;
    };
    std::vector<NodePose> poses = move.posesAt(scaled(Vec3(2.0f, 1.0f, 0.5f)));
    REQUIRE(poses.size() == 1);
    CHECK(poses[0].node == 3);
    CHECK(isNear(poses[0].pose.scale, Vec3(2.0f, 2.0f, 1.5f)));
    CHECK((poses[0].pose.rotation == level.nodes[2].rotation));
    CHECK(isNear(poses[0].pose.position, level.nodes[2].position));

    poses = move.posesAt(scaled(Vec3(1e-6f, 1.0f, 1.0f)));
    CHECK(poses[0].pose.scale.x == doctest::Approx(0.001));
}

TEST_CASE(
    "editor::gizmoMatrix: it is on the origin of the node, or in the middle of a mesh that is elsewhere")
{
    const Pose pose{Vec3(1.0f, 2.0f, 3.0f), turned(90.0f, kUp), Vec3(2.0f)};
    const Mat4 world = pose.matrix();
    CHECK(isNear(Vec3(gizmoMatrix(world, MoveTool::Translate)[3]), pose.position));
    // A table, whose origin is on the floor under it, a little below its box.
    const kay::math::Aabb table{Vec3(-0.5f, 0.02f, -0.5f), Vec3(0.5f, 0.8f, 0.5f)};
    const Mat4 onTable = gizmoMatrix(world, MoveTool::Rotate, table);
    CHECK(isNear(Vec3(onTable[3]), pose.position));
    CHECK(isNear(Vec3(onTable[0]), pose.rotation * Vec3(1.0f, 0.0f, 0.0f))); // without the scale
    // A chair that its file has in the middle of the room, far from its origin.
    const kay::math::Aabb chair{Vec3(4.0f, 0.0f, 1.0f), Vec3(5.0f, 1.0f, 2.0f)};
    const Mat4 onChair = gizmoMatrix(world, MoveTool::Scale, chair);
    CHECK(isNear(Vec3(onChair[3]), Vec3(world * kay::math::Vec4(4.5f, 0.5f, 1.5f, 1.0f))));
    CHECK(glm::length(Vec3(onChair[0])) == doctest::Approx(2.0));
}

TEST_CASE("editor::NodeMove: around a gizmo that is not on the origin, the mesh stays where it is")
{
    const kay::scene::Level level = example();
    const std::array<u32, 1> nodes{2};
    const Mat4 world = worldMatrix(level, 1);
    const kay::math::Aabb bounds{Vec3(4.0f, 0.0f, 1.0f), Vec3(5.0f, 1.0f, 2.0f)};
    for (const MoveTool tool : {MoveTool::Rotate, MoveTool::Scale})
    {
        CAPTURE(static_cast<int>(tool));
        const Mat4 pivot = gizmoMatrix(world, tool, bounds);
        const NodeMove move(level, nodes, tool, pivot);
        Mat4 there = pivot * (tool == MoveTool::Rotate ? glm::mat4_cast(turned(35.0f, kUp)) : Mat4(1.0f));
        if (tool == MoveTool::Scale)
        {
            there[0] *= 1.5f;
            there[2] *= 0.5f;
        }
        kay::scene::Level moved = level;
        place(moved, move.posesAt(there));
        const Vec3 center = Vec3(worldMatrix(moved, 1) * kay::math::Vec4(bounds.center(), 1.0f));
        CHECK(isNear(center, Vec3(pivot[3])));
    }
}
