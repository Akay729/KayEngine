// SPDX-License-Identifier: MIT
// The shapes for the collisions made by hand, which import::loadGltf reads from the names of the nodes.
#include <cmath>
#include <filesystem>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "LevelFile.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

using kay::u32;
using kay::usize;
using kay::assets::kNoIndex;
using kay::assets::SceneAsset;
using kay::math::Vec3;
using kay::tests::box;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;
using kay::tests::TestNode;
using kay::tests::writeLevel;

namespace
{

// A table of 2 x 1 x 1 meters with its node 10 meters along x, twice as large in the scene.
[[nodiscard]] TestNode table()
{
    TestNode node = box("Table", Vec3(0.0f), Vec3(2.0f, 1.0f, 1.0f));
    node.translation = Vec3(10.0f, 0.0f, 0.0f);
    node.scale = Vec3(2.0f);
    return node;
}

[[nodiscard]] kay::math::Aabb boundsOf(const std::vector<Vec3>& positions)
{
    kay::math::Aabb bounds;
    for (const Vec3& position : positions)
    {
        bounds.expand(position);
    }
    return bounds;
}

} // namespace

TEST_CASE("import::loadGltf: a node named after another with .collision gives the shape of its mesh")
{
    const ScratchDirectory folder;
    std::vector<TestNode> nodes = {box("Crate", Vec3(0.0f), Vec3(1.0f)), table()};
    // Over the table in the scene, with a node that has no scale: before the table, and mirrored.
    TestNode shape;
    shape.name = "Table.collision";
    shape.positions = {Vec3(0.0f), Vec3(-4.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 0.0f, 2.0f)};
    shape.indices = {0, 1, 2, 0, 3, 1, 0, 2, 3, 1, 3, 2};
    shape.translation = Vec3(10.0f, 0.0f, 0.0f);
    shape.scale = Vec3(-1.0f, 1.0f, 1.0f);
    nodes.insert(nodes.begin(), shape);
    const std::filesystem::path path = writeLevel(folder, nodes);
    const std::optional<SceneAsset> asset = kay::import::loadGltf(path);
    REQUIRE(asset.has_value());

    // It is not drawn any more.
    REQUIRE(asset->meshes.size() == 2);
    CHECK(asset->meshes[0].name == "Crate");
    CHECK(asset->meshes[1].name == "Table");
    REQUIRE(asset->nodes.size() == 3);
    CHECK(asset->nodes[0].mesh == kNoIndex);
    CHECK(asset->nodes[1].mesh == 0);
    CHECK(asset->nodes[2].mesh == 1);

    // In the space of the table, half as large.
    CHECK(asset->meshes[0].collision.indices.empty());
    const kay::assets::CollisionTriangles& triangles = asset->meshes[1].collision;
    CHECK(triangles.indices.size() == shape.indices.size());
    const kay::math::Aabb bounds = boundsOf(triangles.positions);
    CHECK(glm::distance(bounds.min, Vec3(0.0f)) < 1e-5f);
    CHECK(glm::distance(bounds.max, Vec3(2.0f, 0.5f, 1.0f)) < 1e-5f);

    // The mirror has not turned the triangles inside out.
    const auto volumeOf = [](const std::vector<Vec3>& positions, const std::vector<u32>& indices)
    {
        kay::f32 volume = 0.0f;
        for (usize i = 0; i < indices.size(); i += 3)
        {
            volume += glm::dot(positions[indices[i]],
                               glm::cross(positions[indices[i + 1]], positions[indices[i + 2]])) /
                      6.0f;
        }
        return volume;
    };
    const kay::f32 drawn = volumeOf(shape.positions, shape.indices);
    CHECK(std::abs(drawn) == doctest::Approx(4.0f * 1.0f * 2.0f / 6.0f));
    CHECK(volumeOf(triangles.positions, triangles.indices) == doctest::Approx(drawn / 8.0f));

    // The way of the cooker gives the same.
    const std::optional<kay::import::GltfFile> read = kay::import::readGltf(path);
    REQUIRE(read.has_value());
    REQUIRE(read->asset.meshes.size() == 2);
    CHECK((read->asset.meshes[1].collision.positions == triangles.positions));
}

TEST_CASE("import::loadGltf: names that only look like that of a shape for the collisions are left alone")
{
    const ScratchDirectory folder;
    const std::vector<TestNode> nodes = {table(), box("Table.collisions", Vec3(0.0f), Vec3(1.0f)),
                                         box("collision", Vec3(0.0f), Vec3(1.0f))};
    const std::optional<SceneAsset> asset = kay::import::loadGltf(writeLevel(folder, nodes));
    REQUIRE(asset.has_value());
    CHECK(asset->meshes.size() == 3);
    CHECK(asset->meshes[0].collision.indices.empty());
}

TEST_CASE("import::loadGltf: a shape for the collisions that makes no sense is refused")
{
    const ScratchDirectory folder;
    std::vector<TestNode> nodes = {table()};
    SUBCASE("of an object that is not there")
    {
        nodes.push_back(box("Chair.collision", Vec3(0.0f), Vec3(1.0f)));
    }
    SUBCASE("without a mesh")
    {
        nodes.push_back({"Table.collision", {}, {}});
    }
    SUBCASE("in pieces, as Blender names the copies")
    {
        nodes.push_back(box("Table.collision", Vec3(0.0f), Vec3(1.0f)));
        nodes.push_back(box("Table.collision.001", Vec3(0.0f), Vec3(1.0f)));
    }
    SUBCASE("twice for the same mesh")
    {
        nodes.push_back(box("Table.collision", Vec3(0.0f), Vec3(1.0f)));
        nodes.push_back(box("Table.collision", Vec3(0.0f), Vec3(1.0f)));
    }
    SUBCASE("of an object that its scale makes flat")
    {
        nodes[0].scale.y = 0.0f;
        nodes.push_back(box("Table.collision", Vec3(0.0f), Vec3(1.0f)));
    }
    const std::filesystem::path path = writeLevel(folder, nodes);
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::import::loadGltf(path).has_value());
    CHECK_FALSE(kay::import::readGltf(path).has_value());
}
