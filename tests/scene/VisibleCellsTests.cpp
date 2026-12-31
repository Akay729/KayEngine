// SPDX-License-Identifier: MIT
// scene::VisibleCells: the rooms that are seen through the doors.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "TestCells.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/CellGraph.h"
#include "kay/scene/VisibleCells.h"

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::Portal;
using kay::assets::SceneAsset;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::scene::Camera;
using kay::scene::CellGraph;
using kay::scene::kNoCell;
using kay::scene::ScreenRect;
using kay::scene::VisibleCells;

namespace
{

constexpr f32 kAspect = 16.0f / 9.0f;

[[nodiscard]] CellGraph graphOf(const SceneAsset& level)
{
    CellGraph graph;
    graph.add(level.cells, level.portals);
    return graph;
}

[[nodiscard]] Camera cameraAt(const Vec3& eye, const Vec3& target)
{
    Camera camera;
    camera.position = eye;
    camera.lookAt(target);
    return camera;
}

[[nodiscard]] VisibleCells seenFrom(const CellGraph& graph, const Vec3& eye, const Vec3& target)
{
    const Camera camera = cameraAt(eye, target);
    VisibleCells visible;
    visible.update(graph, eye, camera.projectionMatrix(kAspect) * camera.viewMatrix());
    return visible;
}

// The names of the cells that are visible, in order.
[[nodiscard]] std::string namesOf(const CellGraph& graph, const VisibleCells& visible)
{
    std::string names;
    for (u32 i = 0; i < graph.cells().size(); ++i)
    {
        if (visible.isVisible(i))
        {
            names += graph.cells()[i].name;
        }
    }
    CHECK(names.size() == visible.count());
    return names;
}

[[nodiscard]] std::string seen(const CellGraph& graph, const Vec3& eye, const Vec3& target)
{
    return namesOf(graph, seenFrom(graph, eye, target));
}

// How far along the ray it goes through the portal; nullopt when it does not.
[[nodiscard]] std::optional<f32> hit(const Portal& portal, const Vec3& eye, const Vec3& direction)
{
    const std::vector<Vec3>& corners = portal.corners;
    const Vec3 normal = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
    const f32 slope = glm::dot(direction, normal);
    if (std::abs(slope) < 1e-6f)
    {
        return std::nullopt;
    }
    const f32 distance = glm::dot(corners[0] - eye, normal) / slope;
    const Vec3 point = eye + direction * distance;
    for (usize i = 0; i < corners.size(); ++i)
    {
        const Vec3 side = corners[(i + 1) % corners.size()] - corners[i];
        if (glm::dot(glm::cross(side, point - corners[i]), normal) < 0.0f)
        {
            return std::nullopt;
        }
    }
    return distance;
}

// The cells that a line of sight goes through, from the one where the eye is, until it meets a wall.
[[nodiscard]] std::vector<u32> walk(const CellGraph& graph, const Vec3& eye, const Vec3& direction)
{
    std::vector<u32> cells = {graph.cellAt(eye)};
    f32 reached = 0.0f;
    while (true)
    {
        u32 next = kNoCell;
        for (const u32 index : graph.portalsOf(cells.back()))
        {
            const Portal& portal = graph.portals()[index];
            const std::optional<f32> distance = hit(portal, eye, direction);
            const u32 other = portal.cells[0] == cells.back() ? portal.cells[1] : portal.cells[0];
            if (distance && *distance > reached && std::ranges::find(cells, other) == cells.end())
            {
                next = other;
                reached = *distance;
                break;
            }
        }
        if (next == kNoCell)
        {
            return cells;
        }
        cells.push_back(next);
    }
}

} // namespace

TEST_CASE("scene::ScreenRect: together, in common, and none")
{
    const ScreenRect left{Vec2(-1.0f), Vec2(0.0f, 1.0f)};
    const ScreenRect middle{Vec2(-0.5f), Vec2(0.5f)};
    CHECK(ScreenRect{}.isEmpty());
    CHECK_FALSE(ScreenRect::whole().isEmpty());
    CHECK(ScreenRect::whole().contains(left));
    CHECK_FALSE(left.contains(middle));
    CHECK(left.contains(ScreenRect{}));
    const ScreenRect common = left.intersection(middle);
    CHECK(common.min == Vec2(-0.5f));
    CHECK(common.max == Vec2(0.0f, 0.5f));
    CHECK(left.intersection(ScreenRect{Vec2(0.5f), Vec2(1.0f)}).isEmpty());
    ScreenRect sum;
    sum.merge(ScreenRect{});
    CHECK(sum.isEmpty());
    sum.merge(middle);
    sum.merge(left);
    CHECK(sum.min == Vec2(-1.0f));
    CHECK(sum.max == Vec2(0.5f, 1.0f));
}

TEST_CASE("scene::projectPolygon: in front of the eye, across it, and behind it")
{
    const Camera camera = cameraAt(Vec3(0.0f), Vec3(0.0f, 0.0f, -1.0f));
    const Mat4 clipFromWorld = camera.projectionMatrix(1.0f) * camera.viewMatrix();
    const auto square = [](f32 side, f32 z)
    {
        return std::vector<Vec3>{{-side, -side, z}, {side, -side, z}, {side, side, z}, {-side, side, z}};
    };
    // At a vertical angle of 60 degrees, 2 meters away, the image is 2.31 meters high.
    const ScreenRect front = kay::scene::projectPolygon(square(0.5f, -2.0f), clipFromWorld);
    CHECK(front.min.x == doctest::Approx(-0.433f).epsilon(0.01));
    CHECK(front.max.y == doctest::Approx(0.433f).epsilon(0.01));
    CHECK(kay::scene::projectPolygon(square(0.5f, 2.0f), clipFromWorld).isEmpty());
    // Nearer than the near plane, all around the eye: it is the whole image.
    CHECK(kay::scene::projectPolygon(square(1.0f, -0.01f), clipFromWorld).contains(ScreenRect::whole()));
    // A door on the right that begins behind the eye.
    const std::vector<Vec3> door = {
        {1.0f, -1.0f, 3.0f}, {1.0f, -1.0f, -3.0f}, {1.0f, 1.0f, -3.0f}, {1.0f, 1.0f, 3.0f}};
    const ScreenRect right = kay::scene::projectPolygon(door, clipFromWorld);
    CHECK(right.min.x == doctest::Approx(0.577f).epsilon(0.01));
    CHECK(right.max.x == 1.0f);
}

TEST_CASE("scene::VisibleCells: through the doors that are in the image")
{
    const CellGraph graph = graphOf(kay::tests::threeRooms());
    const Vec3 inA(2.0f, 1.0f, 1.5f);
    CHECK(seen(graph, inA, Vec3(10.0f, 1.0f, 1.5f)) == "abc"); // the two doors are one in front of the other
    CHECK(seen(graph, inA, Vec3(-10.0f, 1.0f, 1.5f)) == "a");  // the door is behind
    CHECK(seen(graph, Vec3(6.0f, 1.0f, 1.5f), Vec3(10.0f, 1.0f, 1.5f)) == "bc");
    CHECK(seen(graph, Vec3(6.0f, 1.0f, 1.5f), Vec3(0.0f, 1.0f, 1.5f)) == "ab");
    // From the side, through the first door there is only the wall of b.
    CHECK(seen(graph, Vec3(2.5f, 1.0f, 3.8f), Vec3(4.0f, 1.0f, 1.5f)) == "ab");
    // Towards the wall beside the door.
    CHECK(seen(graph, Vec3(3.5f, 1.0f, 3.0f), Vec3(4.0f, 1.0f, 6.0f)) == "a");
    // On the threshold, both rooms whatever one looks at.
    CHECK(seen(graph, Vec3(3.98f, 1.0f, 1.5f), Vec3(-10.0f, 1.0f, 1.5f)) == "ab");
    CHECK(seen(graph, Vec3(4.0f, 1.0f, 1.5f), Vec3(4.0f, 1.0f, 10.0f)) == "ab");
    CHECK(seen(graph, Vec3(4.02f, 1.0f, 1.5f), Vec3(-10.0f, 1.0f, 1.5f)) == "ab");
}

TEST_CASE("scene::VisibleCells: two doors to the same room show what is behind each")
{
    // Two doors from a to b, and in the wall across two more rooms, each in line with one of the doors.
    SceneAsset level;
    level.cells = {kay::tests::boxCell("a", Vec3(0.0f), Vec3(4.0f, 3.0f, 4.0f)),
                   kay::tests::boxCell("b", Vec3(4.0f, 0.0f, 0.0f), Vec3(8.0f, 3.0f, 4.0f)),
                   kay::tests::boxCell("c", Vec3(8.0f, 0.0f, 0.0f), Vec3(12.0f, 3.0f, 2.0f)),
                   kay::tests::boxCell("d", Vec3(8.0f, 0.0f, 2.0f), Vec3(12.0f, 3.0f, 4.0f))};
    kay::tests::addDoorAcrossX(level, 0, 1, 4.0f, 0.5f);
    kay::tests::addDoorAcrossX(level, 0, 1, 4.0f, 2.5f);
    kay::tests::addDoorAcrossX(level, 1, 2, 8.0f, 0.0f);
    kay::tests::addDoorAcrossX(level, 1, 3, 8.0f, 3.0f);
    CHECK(seen(graphOf(level), Vec3(0.5f, 1.0f, 2.0f), Vec3(4.0f, 1.0f, 2.0f)) == "abcd");
}

TEST_CASE("scene::VisibleCells: the rectangles and the portals of the way")
{
    const CellGraph graph = graphOf(kay::tests::threeRooms());
    const VisibleCells visible = seenFrom(graph, Vec3(2.0f, 1.0f, 1.5f), Vec3(10.0f, 1.0f, 1.5f));
    CHECK(visible.rectOf(0).contains(ScreenRect::whole()));
    const ScreenRect b = visible.rectOf(1);
    const ScreenRect c = visible.rectOf(2);
    CHECK_FALSE(b.contains(ScreenRect::whole()));
    CHECK(b.contains(c));
    CHECK(c.max.x - c.min.x < (b.max.x - b.min.x) * 0.5f); // the farther door is three times as far
    REQUIRE(visible.portals().size() == 2);
    CHECK(visible.portals()[0].portal == 0);
    CHECK(visible.portals()[1].portal == 1);
    CHECK(visible.portals()[1].rect.contains(c));

    CHECK(visible.isVisible(std::vector<u32>{0, 2}));
    CHECK(visible.isVisible(std::vector<u32>{}));
    const VisibleCells other = seenFrom(graph, Vec3(2.0f, 1.0f, 1.5f), Vec3(-10.0f, 1.0f, 1.5f));
    CHECK_FALSE(other.isVisible(std::vector<u32>{1, 2}));
    CHECK(other.isVisible(std::vector<u32>{1, 0}));
    CHECK(other.rectOf(1).isEmpty());
    CHECK(other.portals().empty());
}

TEST_CASE("scene::VisibleCells: everything, from outside of the level and without one")
{
    VisibleCells visible;
    CHECK(visible.showsEverything());
    CHECK(visible.isVisible(3));
    const CellGraph graph = graphOf(kay::tests::threeRooms());
    visible = seenFrom(graph, Vec3(2.0f, 10.0f, 1.5f), Vec3(2.0f, 0.0f, 1.4f));
    CHECK(visible.showsEverything());
    CHECK(namesOf(graph, visible) == "abc");
    CHECK(visible.rectOf(2).contains(ScreenRect::whole()));
    visible = seenFrom(CellGraph(), Vec3(0.0f), Vec3(1.0f));
    CHECK(visible.showsEverything());
    CHECK(visible.count() == 0);
    visible = seenFrom(graph, Vec3(2.0f, 1.0f, 1.5f), Vec3(-10.0f, 1.0f, 1.5f));
    CHECK_FALSE(visible.showsEverything());
    CHECK(visible.count() == 1);
    CHECK(visible.cellCount() == 3);
    visible.showEverything();
    CHECK(visible.isVisible(2));
    CHECK(visible.count() == 0);
    CHECK(visible.cellCount() == 0);
}

TEST_CASE("scene::VisibleCells: never leaves out a cell that a line of sight reaches")
{
    std::optional<SceneAsset> file =
        kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb");
    REQUIRE(file.has_value());
    std::mt19937 random(20261231); // the same cameras at every run
    const auto number = [&random](f32 min, f32 max)
    {
        return min + (max - min) * static_cast<f32>(random() % 100001) / 100000.0f;
    };
    // The rooms in a ring too, where a cell is reached from two sides.
    for (const SceneAsset& level : {kay::tests::threeRooms(), kay::tests::ringOfRooms(), *file})
    {
        const CellGraph graph = graphOf(level);
        CAPTURE(graph.cells().size());
        u32 missed = 0;
        u32 beyond = 0; // lines of sight that left their first cell
        u32 visibleCells = 0;
        constexpr u32 kCameras = 300;
        for (u32 i = 0; i < kCameras; ++i)
        {
            const kay::math::Aabb& room = graph.cells()[random() % graph.cells().size()].bounds;
            const Vec3 eye(number(room.min.x, room.max.x), number(room.min.y, room.max.y),
                           number(room.min.z, room.max.z));
            Camera camera;
            camera.position = eye;
            camera.yaw = number(-3.14f, 3.14f);
            camera.pitch = number(-0.7f, 0.7f);
            const Mat4 clipFromWorld = camera.projectionMatrix(kAspect) * camera.viewMatrix();
            const Mat4 worldFromClip = glm::inverse(clipFromWorld);
            VisibleCells visible;
            visible.update(graph, eye, clipFromWorld);
            visibleCells += visible.count();
            for (u32 ray = 0; ray < 100; ++ray)
            {
                const kay::math::Vec4 through =
                    worldFromClip * kay::math::Vec4(number(-1.0f, 1.0f), number(-1.0f, 1.0f), 0.5f, 1.0f);
                const Vec3 direction = glm::normalize(Vec3(through) / through.w - eye);
                const std::vector<u32> cells = walk(graph, eye, direction);
                beyond += cells.size() > 1 ? 1u : 0u;
                missed += std::ranges::all_of(cells, [&visible](u32 cell) { return visible.isVisible(cell); })
                              ? 0u
                              : 1u;
            }
        }
        CHECK(missed == 0);
        CHECK(beyond > 500);
        // And it is worth it: most of the level is left out.
        CHECK(visibleCells < kCameras * graph.cells().size() * 3 / 4);
    }
}

TEST_CASE("scene::VisibleCells: the second time it allocates nothing")
{
    const CellGraph graph = graphOf(kay::tests::ringOfRooms());
    const Camera camera = cameraAt(Vec3(1.0f, 1.0f, 1.0f), Vec3(4.0f, 1.0f, 3.0f));
    const Mat4 clipFromWorld = camera.projectionMatrix(kAspect) * camera.viewMatrix();
    VisibleCells visible;
    visible.update(graph, camera.position, clipFromWorld);
    kay::tests::AllocationCounter allocations;
    visible.update(graph, camera.position, clipFromWorld);
    allocations.stop();
    CHECK_MESSAGE(allocations.count() == 0, allocations.report());
}
