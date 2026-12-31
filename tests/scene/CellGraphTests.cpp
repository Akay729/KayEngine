// SPDX-License-Identifier: MIT
// scene::CellGraph: in which cell a point, a box or a sphere is, and what the scene puts in each cell.
#include <algorithm>
#include <array>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/scene/CellGraph.h"
#include "kay/scene/Scene.h"
#include "scene/TestCells.h"

using kay::f32;
using kay::u32;
using kay::assets::Light;
using kay::assets::LightType;
using kay::assets::SceneAsset;
using kay::math::Aabb;
using kay::math::Mat4;
using kay::math::Sphere;
using kay::math::Vec3;
using kay::scene::CellGraph;
using kay::scene::Entity;
using kay::scene::EntityDesc;
using kay::scene::kNoCell;
using kay::scene::LightSource;
using kay::scene::MeshInstance;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::tests::boxCell;
using kay::tests::threeRooms;

namespace
{

using Numbers = std::vector<u32>;

[[nodiscard]] Numbers cellsWith(const CellGraph& graph, const auto& volume)
{
    Numbers cells = {77}; // what was there goes away
    graph.findCells(volume, cells);
    return cells;
}

[[nodiscard]] Numbers list(std::span<const u32> cells)
{
    return {cells.begin(), cells.end()};
}

[[nodiscard]] Mat4 translation(f32 x, f32 y, f32 z)
{
    return glm::translate(Mat4(1.0f), Vec3(x, y, z));
}

} // namespace

TEST_CASE("scene::CellGraph: the cell of a point")
{
    const SceneAsset asset = threeRooms();
    CellGraph graph;
    CHECK(graph.isEmpty());
    CHECK(graph.cellAt(Vec3(1.0f)) == kNoCell);
    CHECK(graph.add(asset.cells, asset.portals) == 0);
    CHECK_FALSE(graph.isEmpty());
    CHECK(graph.cells().size() == 3);

    CHECK(graph.cellAt(Vec3(1.0f, 1.7f, 2.0f)) == 0);
    CHECK(graph.cellAt(Vec3(6.0f, 1.7f, 2.0f)) == 1);
    CHECK(graph.cellAt(Vec3(10.0f, 1.7f, 2.0f)) == 2);
    // On the border of two there is the first; past it, the other.
    CHECK(graph.cellAt(Vec3(4.0f, 1.7f, 2.0f)) == 0);
    CHECK(graph.cellAt(Vec3(4.01f, 1.7f, 2.0f)) == 1);
    CHECK(graph.cellAt(Vec3(0.0f)) == 0); // a corner
    // In the wall between b and c, above the ceiling, under the floor.
    CHECK(graph.cellAt(Vec3(8.25f, 1.7f, 2.0f)) == kNoCell);
    CHECK(graph.cellAt(Vec3(1.0f, 3.1f, 2.0f)) == kNoCell);
    CHECK(graph.cellAt(Vec3(1.0f, -0.1f, 2.0f)) == kNoCell);

    CHECK(list(graph.portalsOf(0)) == Numbers{0});
    CHECK(list(graph.portalsOf(1)) == Numbers{0, 1});
    CHECK(list(graph.portalsOf(2)) == Numbers{1});
}

TEST_CASE("scene::CellGraph: the cells that a box and a sphere are in")
{
    const SceneAsset asset = threeRooms();
    CellGraph graph;
    graph.add(asset.cells, asset.portals);

    const Vec3 middle(2.0f, 1.0f, 2.0f);
    CHECK(cellsWith(graph, Aabb{middle - 0.5f, middle + 0.5f}) == Numbers{0});
    CHECK(cellsWith(graph, Aabb{Vec3(3.0f, 0.0f, 1.0f), Vec3(5.0f, 1.0f, 2.0f)}) == Numbers{0, 1});
    CHECK(cellsWith(graph, Aabb{Vec3(-1.0f), Vec3(20.0f)}) == Numbers{0, 1, 2});
    CHECK(cellsWith(graph, Aabb{Vec3(20.0f), Vec3(21.0f)}).empty());
    CHECK(cellsWith(graph, Aabb{}).empty());
    // A wall that stands on the border, from its own side, and one a sheet thin in the middle of a room.
    CHECK(cellsWith(graph, Aabb{Vec3(3.8f, 0.0f, 0.0f), Vec3(4.0f, 3.0f, 4.0f)}) == Numbers{0});
    CHECK(cellsWith(graph, Aabb{Vec3(4.0f, 0.0f, 0.0f), Vec3(4.2f, 3.0f, 4.0f)}) == Numbers{1});
    CHECK(cellsWith(graph, Aabb{Vec3(6.0f, 0.0f, 0.0f), Vec3(6.0f, 3.0f, 4.0f)}) == Numbers{1});

    CHECK(cellsWith(graph, Sphere{middle, 1.0f}) == Numbers{0});
    CHECK(cellsWith(graph, Sphere{middle, 2.1f}) == Numbers{0, 1});
    CHECK(cellsWith(graph, Sphere{middle, 7.0f}) == Numbers{0, 1, 2});
    // From past a corner: its box touches the room, the sphere does not.
    CHECK(cellsWith(graph, Sphere{Vec3(-1.0f, 1.0f, -1.0f), 1.2f}).empty());
    CHECK(cellsWith(graph, Sphere{Vec3(-1.0f, 1.0f, -1.0f), 1.5f}) == Numbers{0});
}

TEST_CASE("scene::CellGraph: a level that is moved and turned")
{
    const SceneAsset asset = threeRooms();
    CellGraph graph;
    graph.add(asset.cells, asset.portals);
    // 90 degrees around +Y, which takes +X to -Z, then 100 meters away.
    const Mat4 world = translation(100.0f, 0.0f, 0.0f) *
                       glm::rotate(Mat4(1.0f), kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f));
    CHECK(graph.add(asset.cells, asset.portals, world) == 3);
    REQUIRE(graph.cells().size() == 6);
    REQUIRE(graph.portals().size() == 4);

    CHECK(graph.cellAt(Vec3(6.0f, 1.7f, 2.0f)) == 1); // the first level is where it was
    CHECK(graph.cellAt(Vec3(102.0f, 1.7f, -6.0f)) == 4);
    CHECK(graph.cellAt(Vec3(102.0f, 1.7f, -8.25f)) == kNoCell);
    const Aabb& bounds = graph.cells()[4].bounds;
    CHECK(glm::distance(bounds.min, Vec3(100.0f, 0.0f, -8.0f)) < 0.01f);
    CHECK(glm::distance(bounds.max, Vec3(104.0f, 3.0f, -4.0f)) < 0.01f);
    // The portals join the cells of their own level.
    const std::array<u32, 2> joined = {4, 5};
    CHECK((graph.portals()[3].cells == joined));
    CHECK(list(graph.portalsOf(4)) == Numbers{2, 3});
    for (const Vec3& corner : graph.portals()[3].corners)
    {
        CHECK(corner.z == doctest::Approx(-8.0f));
    }
}

TEST_CASE("scene::CellGraph: the edges of a cell")
{
    CellGraph graph;
    SUBCASE("a box has twelve")
    {
        const std::array cells = {boxCell("a", Vec3(1.0f), Vec3(5.0f, 3.0f, 4.0f))};
        graph.add(cells, {});
        const std::span<const CellGraph::Edge> edges = graph.edgesOf(0);
        CHECK(edges.size() == 12);
        f32 total = 0.0f;
        for (const CellGraph::Edge& edge : edges)
        {
            total += glm::distance(edge[0], edge[1]);
        }
        CHECK(total == doctest::Approx(4.0f * (4.0f + 2.0f + 3.0f)).epsilon(0.01));
    }
    SUBCASE("a plane that cuts a corner away adds three")
    {
        std::array cells = {boxCell("a", Vec3(0.0f), Vec3(4.0f))};
        const Vec3 normal = glm::normalize(Vec3(-1.0f));
        cells[0].planes.push_back({normal, -glm::dot(normal, Vec3(4.0f, 4.0f, 3.0f))});
        graph.add(cells, {});
        CHECK(graph.edgesOf(0).size() == 15);
        CHECK(graph.cellAt(Vec3(3.9f)) == kNoCell);
        CHECK(graph.cellAt(Vec3(3.6f)) == 0);
    }
}

TEST_CASE("scene::Scene: the cells of the objects follow them")
{
    Scene scene;
    const SceneAsset asset = threeRooms();
    // An object with a lamp, and beside it one that nobody said how large it is.
    EntityDesc desc;
    desc.transform = translation(2.0f, 1.0f, 2.0f); // in the middle of a
    const Entity object = scene.createEntity(desc);
    const Entity unknown = scene.createEntity(desc);
    const Aabb cube{Vec3(-0.5f), Vec3(0.5f)};
    scene.world().add(object, MeshInstance(0, cube));
    scene.world().add(unknown, MeshInstance(0));
    Light lamp;
    lamp.type = LightType::Point;
    lamp.range = 1.5f;
    scene.world().add(object, LightSource(lamp));
    const auto objectCells = [&]
    {
        return list(scene.world().get<MeshInstance>(object)->cells());
    };
    const auto lightCells = [&]
    {
        return list(scene.world().get<LightSource>(object)->cells());
    };
    const auto move = [&](const Mat4& transform)
    {
        scene.world().get<Transform>(object)->set(transform);
    };
    scene.updateTransforms();
    CHECK(scene.cells().isEmpty());
    CHECK(objectCells().empty());
    CHECK(lightCells().empty());

    // The level comes after them.
    static_cast<void>(scene.addAsset(asset));
    scene.updateTransforms();
    CHECK(scene.cells().cells().size() == 3);
    CHECK(objectCells() == Numbers{0});
    CHECK(lightCells() == Numbers{0});
    CHECK(scene.world().get<MeshInstance>(unknown)->cells().empty());

    SUBCASE("moved into the next room, through the door")
    {
        move(translation(4.0f, 1.0f, 2.0f));
        CHECK(objectCells() == Numbers{0}); // until the next update
        scene.updateTransforms();
        CHECK(objectCells() == Numbers{0, 1});
        CHECK(lightCells() == Numbers{0, 1});
        move(translation(6.0f, 1.0f, 2.0f));
        scene.updateTransforms();
        CHECK(objectCells() == Numbers{1});
        move(translation(50.0f, 1.0f, 2.0f));
        scene.updateTransforms();
        CHECK(objectCells().empty());
        CHECK(lightCells().empty());
    }
    SUBCASE("made larger by its transform")
    {
        move(glm::scale(translation(2.0f, 1.0f, 2.0f), Vec3(5.0f)));
        scene.updateTransforms();
        CHECK(objectCells() == Numbers{0, 1});
        CHECK(lightCells() == Numbers{0}); // the range is in meters, whatever the scale
    }
    SUBCASE("a light whose range or type changes where it is")
    {
        Light& light = scene.world().get<LightSource>(object)->light;
        light.range = 3.0f;
        scene.updateTransforms();
        CHECK(lightCells() == Numbers{0, 1});
        light.range = 0.0f; // no limit: everywhere
        scene.updateTransforms();
        CHECK(lightCells().empty());
        light.range = 1.5f;
        scene.updateTransforms();
        CHECK(lightCells() == Numbers{0});
        light.type = LightType::Directional;
        scene.updateTransforms();
        CHECK(lightCells().empty());
    }
    SUBCASE("objects that come later")
    {
        const Entity second = scene.createEntity(desc);
        scene.updateTransforms();
        scene.world().add(second, MeshInstance(1, cube)); // to an entity that does not move
        scene.world().add(second, LightSource(lamp));
        scene.updateTransforms();
        CHECK(list(scene.world().get<MeshInstance>(second)->cells()) == Numbers{0});
        CHECK(list(scene.world().get<LightSource>(second)->cells()) == Numbers{0});
        // One in the place of another, larger.
        scene.world().add(second, MeshInstance(1, Aabb{Vec3(-2.5f), Vec3(2.5f)}));
        scene.updateTransforms();
        CHECK(list(scene.world().get<MeshInstance>(second)->cells()) == Numbers{0, 1});
    }
    SUBCASE("a second level, placed by its parent")
    {
        EntityDesc parent;
        parent.transform = translation(0.0f, 0.0f, 1.0f);
        kay::scene::AssetPlacement placement;
        placement.parent = scene.createEntity(parent);
        static_cast<void>(scene.addAsset(asset, placement));
        scene.updateTransforms();
        CHECK(objectCells() == Numbers{0, 3});
    }
    CHECK(scene.systemMemoryBytes() > scene.cells().systemMemoryBytes());
    CHECK(scene.cells().systemMemoryBytes() > 0);
}
