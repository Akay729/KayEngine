// SPDX-License-Identifier: MIT
// A glTF file that becomes a level (kay/import/LevelImport.h): the level shows what the file shows.
#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/LevelImport.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/scene/Level.h"

namespace
{

using kay::f32;
using kay::Guid;
using kay::u32;
using kay::usize;
using kay::assets::CookedScene;
using kay::assets::kNoIndex;
using kay::assets::Node;
using kay::assets::SceneAsset;
using kay::import::GltfFile;
using kay::scene::Level;
using kay::scene::LevelNode;

const Guid kModel = kay::derivedGuid({}, "test", "model");

[[nodiscard]] GltfFile readTestFile(const std::filesystem::path& path)
{
    const kay::tests::ExpectedErrors expectedErrors; // the warnings that the test files make on purpose
    std::optional<GltfFile> file = kay::import::readGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / path);
    REQUIRE(file.has_value());
    return std::move(*file);
}

[[nodiscard]] Level levelOf(const GltfFile& file)
{
    return kay::import::levelFromScene(file.asset, file.poses, {kModel, "scenes/model.glb"});
}

// What the engine draws of `level`, whose model is `asset`.
[[nodiscard]] SceneAsset build(const Level& level, const SceneAsset& asset)
{
    std::vector<CookedScene> models(1);
    models[0].asset = asset;
    models[0].meshes = kay::assets::cookedMeshGuids(kModel, asset.meshes);
    models[0].images.resize(asset.images.size());
    std::optional<CookedScene> built = kay::scene::buildLevel(level, std::move(models), "test");
    REQUIRE(built.has_value());
    return std::move(built->asset);
}

void checkSameLight(const SceneAsset& builtAsset, const Node& built, const SceneAsset& asset,
                    const Node& source)
{
    REQUIRE((built.light == kNoIndex) == (source.light == kNoIndex));
    if (source.light == kNoIndex)
    {
        return;
    }
    kay::assets::Light light = builtAsset.lights[built.light];
    CHECK(light.name == source.name); // a light of a level has the name of its node
    light.name = asset.lights[source.light].name;
    CHECK((light == asset.lights[source.light]));
}

[[nodiscard]] bool isShape(const Node& node)
{
    return node.name.starts_with("cell.") || node.name.starts_with("portal.");
}

} // namespace

TEST_CASE("import::levelFromScene: the nodes, the meshes and the lights of the glTF file")
{
    const GltfFile file = readTestFile("import/data/scene.gltf");
    const Level level = levelOf(file);
    CHECK(kay::scene::findProblem(level).empty());
    REQUIRE(level.models.size() == 1);
    CHECK((level.models[0].guid == kModel));
    REQUIRE(level.nodes.size() == file.asset.nodes.size());
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        CHECK(level.nodes[i].id == i + 1);
    }

    const SceneAsset built = build(level, file.asset);
    REQUIRE(built.nodes.size() == file.asset.nodes.size());
    for (usize i = 0; i < built.nodes.size(); ++i)
    {
        const Node& source = file.asset.nodes[i];
        CAPTURE(source.name);
        CHECK(built.nodes[i].name == source.name);
        CHECK(built.nodes[i].parent == source.parent);
        CHECK(built.nodes[i].mesh == source.mesh);
        CHECK(built.nodes[i].mass == source.mass);
        // To the last bit, or the images would not be the same.
        CHECK(built.nodes[i].localTransform == source.localTransform);
        CHECK(built.nodes[i].worldTransform == source.worldTransform);
        checkSameLight(built, built.nodes[i], file.asset, source);
    }
    CHECK(built.materials.size() == file.asset.materials.size());
}

TEST_CASE("import::levelFromScene: the cells of the test level, without the nodes that gave their shape")
{
    const GltfFile file = readTestFile("scene/data/level.glb");
    const Level level = levelOf(file);
    CHECK(kay::scene::findProblem(level).empty());
    const auto shapes = static_cast<usize>(std::ranges::count_if(file.asset.nodes, isShape));
    REQUIRE(shapes > 0);
    CHECK(level.nodes.size() == file.asset.nodes.size() - shapes);

    const SceneAsset built = build(level, file.asset);
    usize at = 0;
    for (const Node& source : file.asset.nodes)
    {
        if (isShape(source))
        {
            continue;
        }
        const Node& node = built.nodes[at++];
        CAPTURE(source.name);
        CHECK(node.name == source.name);
        CHECK(node.mesh == source.mesh);
        CHECK(node.worldTransform == source.worldTransform);
        checkSameLight(built, node, file.asset, source);
    }
    REQUIRE(built.cells.size() == file.asset.cells.size());
    for (usize i = 0; i < built.cells.size(); ++i)
    {
        const kay::assets::Cell& source = file.asset.cells[i];
        CAPTURE(source.name);
        CHECK(built.cells[i].name == source.name);
        CHECK((built.cells[i].bounds == source.bounds));
        REQUIRE(built.cells[i].planes.size() == source.planes.size());
        for (const kay::math::Plane& plane : source.planes)
        {
            CHECK((std::ranges::find(built.cells[i].planes, plane) != built.cells[i].planes.end()));
        }
    }
    REQUIRE(built.portals.size() == file.asset.portals.size());
    for (usize i = 0; i < built.portals.size(); ++i)
    {
        CHECK(built.portals[i].name == file.asset.portals[i].name);
        CHECK((built.portals[i].cells == file.asset.portals[i].cells));
        CHECK((built.portals[i].corners == file.asset.portals[i].corners));
    }
}

TEST_CASE("import::levelFromScene: a shape with something under it stays, and is not drawn")
{
    SceneAsset asset;
    const auto add = [&asset](std::string_view name, u32 parent)
    {
        Node& node = asset.nodes.emplace_back();
        node.name = name;
        node.parent = parent;
    };
    add("Chair.collision", kNoIndex);
    add("cell.hall", kNoIndex);
    add("Group", 1);
    add("Chair", kNoIndex);
    const Level level = kay::import::levelFromScene(asset, {}, {kModel, "scenes/model.glb"});
    REQUIRE(level.nodes.size() == 3);
    CHECK(level.nodes[0].name == "cell.hall");
    CHECK(level.nodes[1].name == "Group");
    CHECK(level.nodes[1].parent == level.nodes[0].id);
    CHECK(level.nodes[2].name == "Chair");
    CHECK(level.nodes[2].id == 3);
}

TEST_CASE("import::replaceLights: the lights of another file, each on a node of its own")
{
    const GltfFile file = readTestFile("import/data/scene.gltf");
    Level level = levelOf(file);
    const usize before = level.nodes.size();
    const auto lightsOf = [](const Level& from)
    {
        return std::ranges::count_if(from.nodes,
                                     [](const LevelNode& node) { return node.light.has_value(); });
    };
    REQUIRE(lightsOf(level) == 2);

    SceneAsset lights;
    lights.lights.emplace_back().intensity = 7.0f;
    Node& lamp = lights.nodes.emplace_back();
    lamp.name = "New lamp";
    lamp.light = 0;
    const kay::math::Pose pose{{1.0f, 2.0f, 3.0f}, glm::angleAxis(0.3f, kay::math::Vec3(1.0f, 0.0f, 0.0f))};
    const kay::math::Mat4 matrix = pose.matrix();
    for (int i = 0; i < 16; ++i)
    {
        lamp.worldTransform[static_cast<usize>(i)] = matrix[i / 4][i % 4];
    }
    lamp.localTransform = lamp.worldTransform;
    lights.nodes.emplace_back().name = "Nothing";

    kay::import::replaceLights(level, lights, std::array{pose});
    CHECK(kay::scene::findProblem(level).empty());
    CHECK(lightsOf(level) == 1);
    // "Sun" had only its light; "Lamp" has a child, and stays without.
    CHECK(level.nodes.size() == before);
    CHECK(std::ranges::find(level.nodes, "Sun", &LevelNode::name) == level.nodes.end());
    const auto old = std::ranges::find(level.nodes, "Lamp", &LevelNode::name);
    REQUIRE(old != level.nodes.end());
    CHECK_FALSE(old->light.has_value());
    const LevelNode& added = level.nodes.back();
    CHECK(added.name == "New lamp");
    CHECK(added.light->intensity == 7.0f);
    CHECK((added.pose() == pose));
}
