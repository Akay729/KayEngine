// SPDX-License-Identifier: MIT
// The cells and the portals of a level, which import::loadGltf reads from the names of the nodes.
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "LevelFile.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::Cell;
using kay::assets::kNoIndex;
using kay::assets::Portal;
using kay::assets::SceneAsset;
using kay::math::Aabb;
using kay::math::Vec3;
using kay::tests::box;
using kay::tests::ExpectedErrors;
using kay::tests::polygon;
using kay::tests::prism;
using kay::tests::ScratchDirectory;
using kay::tests::TestNode;
using kay::tests::writeLevel;

namespace
{

// The opening at x = 4 between the two rooms of twoRooms.
[[nodiscard]] TestNode doorway(std::string name)
{
    return polygon(std::move(name),
                   {{4.0f, 0.0f, 1.0f}, {4.0f, 0.0f, 2.0f}, {4.0f, 2.0f, 2.0f}, {4.0f, 2.0f, 1.0f}});
}

// Two rooms side by side, 4 x 3 x 3 meters.
[[nodiscard]] std::vector<TestNode> twoRooms()
{
    return {box("cell.a", Vec3(0.0f), Vec3(4.0f, 3.0f, 3.0f)),
            box("cell.b", Vec3(4.0f, 0.0f, 0.0f), Vec3(8.0f, 3.0f, 3.0f))};
}

[[nodiscard]] bool isNear(const Vec3& a, const Vec3& b)
{
    return glm::distance(a, b) < 1e-4f;
}

} // namespace

TEST_CASE("import::loadGltf: the nodes named cell and portal become the cells and portals of the scene")
{
    const ScratchDirectory folder;
    std::vector<TestNode> nodes = twoRooms();
    nodes.push_back(box("Crate", Vec3(1.0f, 0.0f, 1.0f), Vec3(2.0f, 1.0f, 2.0f)));
    // Before the cells it names, and with corners that make no turn: they are not corners.
    nodes.insert(nodes.begin(), polygon("portal.a.b", {{4.0f, 0.0f, 1.0f},
                                                       {4.0f, 0.0f, 1.5f},
                                                       {4.0f, 0.0f, 2.0f},
                                                       {4.0f, 2.0f, 2.0f},
                                                       {4.0f, 2.0f, 1.0f}}));
    nodes.push_back(doorway("portal.b.a.second"));
    // A room that its node moves, with a slanted wall.
    nodes.push_back(prism("cell.c",
                          {{0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 3.0f}, {0.0f, 0.0f, 3.0f}},
                          Vec3(0.0f, 3.0f, 0.0f)));
    nodes.back().translation = Vec3(8.0f, 0.0f, 0.0f);
    const std::filesystem::path path = writeLevel(folder, nodes);
    const std::optional<SceneAsset> asset = kay::import::loadGltf(path);
    REQUIRE(asset.has_value());

    REQUIRE(asset->cells.size() == 3);
    CHECK(asset->cells[0].name == "a");
    CHECK(asset->cells[1].name == "b");
    CHECK(asset->cells[2].name == "c");
    CHECK((asset->cells[1].bounds == Aabb{{4.0f, 0.0f, 0.0f}, {8.0f, 3.0f, 3.0f}}));
    CHECK((asset->cells[2].bounds == Aabb{{8.0f, 0.0f, 0.0f}, {12.0f, 3.0f, 3.0f}}));
    for (const Cell& cell : asset->cells)
    {
        CAPTURE(cell.name);
        CHECK(cell.planes.size() == 6);
        // A unit normal that points inside.
        const Vec3 inside = cell.bounds.min + Vec3(1.0f);
        for (const kay::math::Plane& plane : cell.planes)
        {
            CHECK(glm::length(plane.normal) == doctest::Approx(1.0f));
            CHECK(plane.distance(inside) > 0.9f);
        }
    }
    // Behind the slanted wall, although in the box.
    CHECK(std::ranges::any_of(asset->cells[2].planes, [](const kay::math::Plane& plane)
                              { return plane.distance(Vec3(11.8f, 1.0f, 2.8f)) < -0.5f; }));

    REQUIRE(asset->portals.size() == 2);
    CHECK(asset->portals[0].name == "a.b");
    CHECK((asset->portals[0].cells == std::array<u32, 2>{0, 1}));
    CHECK(asset->portals[1].name == "b.a.second");
    CHECK((asset->portals[1].cells == std::array<u32, 2>{1, 0}));
    for (const Portal& portal : asset->portals)
    {
        CAPTURE(portal.name);
        REQUIRE(portal.corners.size() == 4);
        // The four corners of the opening, each beside the next one.
        for (const Vec3& corner : doorway("").positions)
        {
            CHECK(std::ranges::any_of(portal.corners,
                                      [&corner](const Vec3& other) { return isNear(corner, other); }));
        }
        for (usize i = 0; i < 4; ++i)
        {
            const Vec3 side = portal.corners[(i + 1) % 4] - portal.corners[i];
            CHECK(std::min(std::abs(side.y), std::abs(side.z)) < 1e-4f);
        }
    }

    // The nodes are all there, and only the crate has a mesh to draw.
    REQUIRE(asset->nodes.size() == nodes.size());
    REQUIRE(asset->meshes.size() == 1);
    CHECK(asset->meshes[0].name == "Crate");
    for (const kay::assets::Node& node : asset->nodes)
    {
        CAPTURE(node.name);
        CHECK(node.mesh == (node.name == "Crate" ? 0 : kNoIndex));
    }

    // The way of the cooker gives the same.
    const std::optional<kay::import::GltfFile> read = kay::import::readGltf(path);
    REQUIRE(read.has_value());
    CHECK((read->asset.cells == asset->cells));
    CHECK((read->asset.portals == asset->portals));
    CHECK(read->asset.meshes.size() == 1);
}

TEST_CASE("import::loadGltf: a level whose cells or portals make no sense is refused")
{
    const ScratchDirectory folder;
    std::vector<TestNode> nodes = twoRooms();
    SUBCASE("a portal of a cell that is not there")
    {
        nodes.push_back(doorway("portal.a.kitchen"));
    }
    SUBCASE("a portal that names one cell")
    {
        nodes.push_back(doorway("portal.a"));
    }
    SUBCASE("a portal from a cell to itself")
    {
        nodes.push_back(doorway("portal.b.b"));
    }
    SUBCASE("a portal without a shape")
    {
        nodes.push_back({"portal.a.b", {}, {}});
    }
    SUBCASE("a portal that is not flat")
    {
        nodes.push_back(doorway("portal.a.b"));
        nodes.back().positions[2].x += 0.1f;
    }
    SUBCASE("a portal that is not convex")
    {
        nodes.push_back(polygon(
            "portal.a.b", {{4.0f, 0.5f, 1.2f}, {4.0f, 0.0f, 2.0f}, {4.0f, 2.0f, 1.0f}, {4.0f, 0.0f, 0.0f}}));
    }
    SUBCASE("a cell without a name")
    {
        nodes.push_back(box("cell.", Vec3(8.0f), Vec3(9.0f)));
    }
    SUBCASE("a cell with the name that Blender gives to a copy")
    {
        nodes.push_back(box("cell.a.001", Vec3(8.0f), Vec3(9.0f)));
    }
    SUBCASE("two cells with the same name")
    {
        nodes.push_back(box("cell.a", Vec3(8.0f), Vec3(9.0f)));
    }
    SUBCASE("a cell without a shape")
    {
        nodes.push_back({"cell.c", {}, {}});
    }
    SUBCASE("a flat cell")
    {
        nodes.push_back(doorway("cell.c"));
    }
    SUBCASE("a cell that is not convex: a room with the shape of an L")
    {
        nodes.push_back(prism("cell.c",
                              {{0.0f, 0.0f, 4.0f},
                               {4.0f, 0.0f, 4.0f},
                               {4.0f, 0.0f, 6.0f},
                               {2.0f, 0.0f, 6.0f},
                               {2.0f, 0.0f, 8.0f},
                               {0.0f, 0.0f, 8.0f}},
                              Vec3(0.0f, 3.0f, 0.0f)));
    }
    const std::filesystem::path path = writeLevel(folder, nodes);
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::import::loadGltf(path).has_value());
    CHECK_FALSE(kay::import::readGltf(path).has_value());
}
