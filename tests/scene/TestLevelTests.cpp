// SPDX-License-Identifier: MIT
// The level that content/scenes/make_test_level.py makes, in the small version of the tests:
// tests/scene/data/level.glb, of 6 rooms without pieces nor textures. The entry kay-test-level of ctest makes
// it again and compares.
#include <algorithm>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Math.h"
#include "kay/scene/CellGraph.h"
#include "kay/scene/Scene.h"

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::Cell;
using kay::assets::Portal;
using kay::assets::SceneAsset;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::scene::CellGraph;
using kay::scene::kNoCell;
using kay::scene::LightSource;
using kay::scene::MeshInstance;
using kay::scene::Scene;
using kay::scene::WorldTransform;

namespace
{

constexpr usize kRooms = 6;

[[nodiscard]] SceneAsset testLevel()
{
    std::optional<SceneAsset> level =
        kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb");
    REQUIRE(level.has_value());
    return std::move(*level);
}

[[nodiscard]] bool isRoom(const Cell& cell)
{
    return cell.name.starts_with("room-");
}

} // namespace

TEST_CASE("scene: the test level has a cell for each room, and a way from any of them to any other")
{
    const SceneAsset level = testLevel();
    CHECK(std::ranges::count_if(level.cells, isRoom) == kRooms);
    CellGraph graph;
    graph.add(level.cells, level.portals);

    for (u32 i = 0; i < graph.cells().size(); ++i)
    {
        const Cell& cell = graph.cells()[i];
        CAPTURE(cell.name);
        CHECK(graph.cellAt(cell.bounds.center()) == i);
        CHECK(graph.edgesOf(i).size() == 12);
        // A corridor joins two rooms.
        CHECK(graph.portalsOf(i).size() >= (isRoom(cell) ? 1u : 2u));
    }
    for (const Portal& portal : graph.portals())
    {
        CAPTURE(portal.name);
        CHECK(portal.corners.size() == 4);
        Vec3 center(0.0f);
        for (const Vec3& corner : portal.corners)
        {
            center += corner * 0.25f;
        }
        // On the border of both: a step to one side is in the one, a step to the other in the other.
        const Vec3 normal = glm::normalize(
            glm::cross(portal.corners[1] - portal.corners[0], portal.corners[2] - portal.corners[0]));
        std::vector<u32> sides = {graph.cellAt(center + normal * 0.1f), graph.cellAt(center - normal * 0.1f)};
        std::ranges::sort(sides);
        std::vector<u32> joined(portal.cells.begin(), portal.cells.end());
        std::ranges::sort(joined);
        CHECK(sides == joined);
    }

    // From the first room, through the portals.
    std::vector<u32> reached = {0};
    for (usize i = 0; i < reached.size(); ++i)
    {
        for (const u32 index : graph.portalsOf(reached[i]))
        {
            for (const u32 next : graph.portals()[index].cells)
            {
                if (std::ranges::find(reached, next) == reached.end())
                {
                    reached.push_back(next);
                }
            }
        }
    }
    CHECK(reached.size() == graph.cells().size());
}

TEST_CASE("scene: every object and every light of the test level is in a cell")
{
    const SceneAsset level = testLevel();
    Scene scene;
    static_cast<void>(scene.addAsset(level));
    scene.updateTransforms();
    CHECK(scene.world().store<MeshInstance>().size() > 100);
    CHECK(scene.world().store<LightSource>().size() > kRooms);

    u32 outside = 0;
    u32 inMany = 0;
    scene.world().each<const MeshInstance>(
        [&](const MeshInstance& instance)
        {
            outside += instance.cells().empty() ? 1u : 0u;
            inMany += instance.cells().size() > 2 ? 1u : 0u;
        });
    CHECK(outside == 0);
    CHECK(inMany == 0);
    scene.world().each<const LightSource, const WorldTransform>(
        [&](const LightSource& source, const WorldTransform& place)
        {
            CAPTURE(source.light.name);
            const std::span<const u32> cells = source.cells();
            const u32 home = scene.cells().cellAt(Vec3(place.matrix()[3]));
            CHECK(home != kNoCell);
            CHECK(std::ranges::find(cells, home) != cells.end());
        });
}
