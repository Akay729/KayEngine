// SPDX-License-Identifier: MIT
// scene::Scene, without a GPU: the hierarchy and its world transforms, instances and lights, destruction, and
// a scene built from the glTF test scene of tests/import/data/ (see make_test_gltf.py).
#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Math.h"
#include "kay/scene/Scene.h"

#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests folder (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::LightType;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::scene::LightHandle;
using kay::scene::MeshInstanceHandle;
using kay::scene::NodeDesc;
using kay::scene::NodeHandle;
using kay::scene::Scene;

[[nodiscard]] Mat4 translation(f32 x, f32 y, f32 z)
{
    return glm::translate(Mat4(1.0f), Vec3(x, y, z));
}

[[nodiscard]] Vec3 origin(const Mat4& transform)
{
    return Vec3(transform[3]);
}

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CHECK(actual.x == doctest::Approx(expected.x));
    CHECK(actual.y == doctest::Approx(expected.y));
    CHECK(actual.z == doctest::Approx(expected.z));
}

[[nodiscard]] NodeHandle createNode(Scene& scene, const char* name, NodeHandle parent, const Mat4& local)
{
    NodeDesc desc;
    desc.name = name;
    desc.parent = parent;
    desc.localTransform = local;
    return scene.createNode(desc);
}

} // namespace

TEST_CASE("scene::Scene: world transforms follow the hierarchy")
{
    Scene scene;
    const NodeHandle root = createNode(scene, "Root", {}, translation(1.0f, 0.0f, 0.0f));
    const NodeHandle child = createNode(scene, "Child", root, translation(0.0f, 2.0f, 0.0f));
    const NodeHandle grandchild = createNode(scene, "Grandchild", child, translation(0.0f, 0.0f, 3.0f));
    CHECK(scene.nodeCount() == 3);
    CHECK(scene.isAlive(child));
    CHECK(scene.name(child) == "Child");
    CHECK(scene.parent(grandchild) == child);
    CHECK_FALSE(scene.parent(root).isValid());
    // A new node has its world transform at once.
    checkNear(origin(scene.worldTransform(grandchild)), {1.0f, 2.0f, 3.0f});

    SUBCASE("a moved parent carries its descendants, at the next updateTransforms")
    {
        scene.setLocalTransform(root, translation(10.0f, 0.0f, 0.0f));
        CHECK(scene.localTransform(root) == translation(10.0f, 0.0f, 0.0f));
        // World transforms change only in updateTransforms.
        checkNear(origin(scene.worldTransform(grandchild)), {1.0f, 2.0f, 3.0f});
        scene.updateTransforms();
        checkNear(origin(scene.worldTransform(root)), {10.0f, 0.0f, 0.0f});
        checkNear(origin(scene.worldTransform(child)), {10.0f, 2.0f, 0.0f});
        checkNear(origin(scene.worldTransform(grandchild)), {10.0f, 2.0f, 3.0f});
    }
    SUBCASE("a turned parent turns its children around it")
    {
        // 90 degrees around +Y: the grandchild's offset along +Z becomes one along +X.
        scene.setLocalTransform(child, translation(0.0f, 2.0f, 0.0f) * glm::rotate(Mat4(1.0f),
                                                                                   kay::math::radians(90.0f),
                                                                                   Vec3(0.0f, 1.0f, 0.0f)));
        scene.updateTransforms();
        checkNear(origin(scene.worldTransform(grandchild)), {4.0f, 2.0f, 0.0f});
    }
    SUBCASE("a moved child leaves its parent where it is")
    {
        scene.setLocalTransform(grandchild, translation(0.0f, 0.0f, -1.0f));
        scene.updateTransforms();
        checkNear(origin(scene.worldTransform(child)), {1.0f, 2.0f, 0.0f});
        checkNear(origin(scene.worldTransform(grandchild)), {1.0f, 2.0f, -1.0f});
    }
    SUBCASE("a node created under a parent that has moved since the last update follows it")
    {
        scene.setLocalTransform(root, translation(5.0f, 0.0f, 0.0f));
        const NodeHandle late = createNode(scene, "Late", root, translation(0.0f, 0.0f, 1.0f));
        scene.updateTransforms();
        checkNear(origin(scene.worldTransform(late)), {5.0f, 0.0f, 1.0f});
    }
}

TEST_CASE("scene::Scene: previousWorldTransform is the world transform before the last update")
{
    Scene scene;
    const NodeHandle root = createNode(scene, "Root", {}, translation(1.0f, 0.0f, 0.0f));
    const NodeHandle child = createNode(scene, "Child", root, translation(0.0f, 2.0f, 0.0f));
    // A new node has not moved, before and after its first update.
    checkNear(origin(scene.previousWorldTransform(child)), {1.0f, 2.0f, 0.0f});
    scene.updateTransforms();
    checkNear(origin(scene.previousWorldTransform(child)), {1.0f, 2.0f, 0.0f});

    // A moved parent: the children were where the parent left them.
    scene.setLocalTransform(root, translation(3.0f, 0.0f, 0.0f));
    scene.updateTransforms();
    checkNear(origin(scene.previousWorldTransform(root)), {1.0f, 0.0f, 0.0f});
    checkNear(origin(scene.previousWorldTransform(child)), {1.0f, 2.0f, 0.0f});
    checkNear(origin(scene.worldTransform(child)), {3.0f, 2.0f, 0.0f});

    // A node created now, under the moved parent, has not moved; the others stand still at the next update.
    const NodeHandle late = createNode(scene, "Late", root, translation(0.0f, 0.0f, 1.0f));
    checkNear(origin(scene.previousWorldTransform(late)), {3.0f, 0.0f, 1.0f});
    scene.updateTransforms();
    checkNear(origin(scene.previousWorldTransform(late)), {3.0f, 0.0f, 1.0f});
    checkNear(origin(scene.previousWorldTransform(root)), {3.0f, 0.0f, 0.0f});
    checkNear(origin(scene.previousWorldTransform(child)), {3.0f, 2.0f, 0.0f});
}

TEST_CASE("scene::Scene: instances and lights take the world transform of their node")
{
    Scene scene;
    const NodeHandle node = createNode(scene, "Lamp", {}, translation(0.0f, 3.0f, 0.0f));
    const MeshInstanceHandle instance = scene.createMeshInstance(node, 7);
    kay::assets::Light spot;
    spot.type = LightType::Spot;
    spot.intensity = 50.0f;
    const LightHandle light = scene.createLight(node, spot);
    CHECK(scene.meshInstanceCount() == 1);
    CHECK(scene.lightCount() == 1);
    CHECK(scene.node(instance) == node);
    CHECK(scene.mesh(instance) == 7);
    CHECK(scene.node(light) == node);
    CHECK(scene.light(light).type == LightType::Spot);
    scene.light(light).intensity = 80.0f; // light values change in place

    u32 visited = 0;
    scene.forEachMeshInstance(
        [&](MeshInstanceHandle handle, u32 mesh, const Mat4& world)
        {
            ++visited;
            CHECK(handle == instance);
            CHECK(mesh == 7);
            checkNear(origin(world), {0.0f, 3.0f, 0.0f});
        });
    scene.forEachLight(
        [&](LightHandle handle, const kay::assets::Light& value, const Mat4& world)
        {
            ++visited;
            CHECK(handle == light);
            CHECK(value.intensity == 80.0f);
            checkNear(origin(world), {0.0f, 3.0f, 0.0f});
        });
    CHECK(visited == 2);

    scene.destroyMeshInstance(instance);
    scene.destroyLight(light);
    CHECK_FALSE(scene.isAlive(instance));
    CHECK_FALSE(scene.isAlive(light));
    CHECK(scene.isAlive(node));
    CHECK(scene.meshInstanceCount() == 0);
    CHECK(scene.lightCount() == 0);
    // Stale handles are ignored.
    scene.destroyMeshInstance(instance);
    scene.destroyLight(light);
}

TEST_CASE("scene::Scene: destroying a node destroys what hangs from it")
{
    Scene scene;
    const NodeHandle root = createNode(scene, "Root", {}, Mat4(1.0f));
    const NodeHandle child = createNode(scene, "Child", root, Mat4(1.0f));
    const NodeHandle grandchild = createNode(scene, "Grandchild", child, Mat4(1.0f));
    const NodeHandle sibling = createNode(scene, "Sibling", root, translation(0.0f, 0.0f, 1.0f));
    static_cast<void>(scene.createMeshInstance(child, 0));
    static_cast<void>(scene.createMeshInstance(grandchild, 1));
    const MeshInstanceHandle kept = scene.createMeshInstance(sibling, 2);
    static_cast<void>(scene.createLight(grandchild, kay::assets::Light{}));

    scene.destroyNode(child);
    CHECK_FALSE(scene.isAlive(child));
    CHECK_FALSE(scene.isAlive(grandchild));
    CHECK(scene.isAlive(root));
    CHECK(scene.isAlive(sibling));
    CHECK(scene.nodeCount() == 2);
    CHECK(scene.meshInstanceCount() == 1);
    CHECK(scene.isAlive(kept));
    CHECK(scene.lightCount() == 0);

    // The rest of the hierarchy keeps working.
    scene.setLocalTransform(root, translation(0.0f, 1.0f, 0.0f));
    scene.updateTransforms();
    checkNear(origin(scene.worldTransform(sibling)), {0.0f, 1.0f, 1.0f});

    // Destroyed and invalid handles are ignored, and a new node does not revive an old handle.
    scene.destroyNode(child);
    scene.destroyNode(NodeHandle{});
    const NodeHandle added = createNode(scene, "Added", root, Mat4(1.0f));
    CHECK(added != child);
    CHECK_FALSE(scene.isAlive(child));
    CHECK(scene.nodeCount() == 3);

    // Destroying a root empties the scene.
    scene.destroyNode(root);
    CHECK(scene.nodeCount() == 0);
    CHECK(scene.meshInstanceCount() == 0);
}

TEST_CASE("scene::Scene: addAsset builds the nodes, instances and lights of a glTF scene")
{
    std::optional<kay::assets::SceneAsset> asset;
    {
        // The test scene warns on purpose, about a line and missing tangents.
        const kay::tests::ExpectedErrors expectedErrors;
        asset = kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" /
                                      "scene.gltf");
    }
    REQUIRE(asset.has_value());
    Scene scene;

    // (mesh, node) of every instance, sorted by mesh.
    const auto instances = [&scene]
    {
        std::vector<std::pair<u32, NodeHandle>> found;
        scene.forEachMeshInstance([&found, &scene](MeshInstanceHandle handle, u32 mesh, const Mat4&)
                                  { found.emplace_back(mesh, scene.node(handle)); });
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        return found;
    };

    SUBCASE("as roots of the scene")
    {
        const std::vector<NodeHandle> nodes = scene.addAsset(*asset);
        REQUIRE(nodes.size() == asset->nodes.size());
        CHECK(scene.nodeCount() == 5);
        for (usize i = 0; i < nodes.size(); ++i)
        {
            const kay::assets::Node& source = asset->nodes[i];
            CAPTURE(source.name);
            CHECK(scene.name(nodes[i]) == source.name);
            if (source.parent == kay::assets::kNoIndex)
            {
                CHECK_FALSE(scene.parent(nodes[i]).isValid());
            }
            else
            {
                CHECK(scene.parent(nodes[i]) == nodes[source.parent]);
            }
            // The same world transform loadGltf computed.
            const Mat4& world = scene.worldTransform(nodes[i]);
            for (usize column = 0; column < 4; ++column)
            {
                for (usize row = 0; row < 4; ++row)
                {
                    CHECK(
                        world[static_cast<Mat4::length_type>(column)][static_cast<Mat4::length_type>(row)] ==
                        doctest::Approx(source.worldTransform[column * 4 + row]));
                }
            }
        }
        // PanelNode (node 1) places mesh 0, WedgeNode (node 3) mesh 1.
        const std::vector<std::pair<u32, NodeHandle>> found = instances();
        REQUIRE(found.size() == 2);
        CHECK(found[0] == std::pair<u32, NodeHandle>(0u, nodes[1]));
        CHECK(found[1] == std::pair<u32, NodeHandle>(1u, nodes[3]));
        // Lamp (node 2) places the spot light, Sun (node 4) the directional one; the third light of the file
        // is placed by no node.
        CHECK(scene.lightCount() == 2);
        std::vector<std::pair<LightType, NodeHandle>> lights;
        scene.forEachLight([&lights, &scene](LightHandle handle, const kay::assets::Light& light, const Mat4&)
                           { lights.emplace_back(light.type, scene.node(handle)); });
        CHECK(std::find(lights.begin(), lights.end(),
                        std::pair<LightType, NodeHandle>(LightType::Spot, nodes[2])) != lights.end());
        CHECK(std::find(lights.begin(), lights.end(),
                        std::pair<LightType, NodeHandle>(LightType::Directional, nodes[4])) != lights.end());
    }

    SUBCASE("under a node, with its meshes numbered from firstMesh")
    {
        const NodeHandle anchor = createNode(scene, "Anchor", {}, translation(0.0f, 0.0f, 10.0f));
        kay::scene::AssetPlacement placement;
        placement.parent = anchor;
        placement.firstMesh = 5;
        const std::vector<NodeHandle> nodes = scene.addAsset(*asset, placement);
        REQUIRE(nodes.size() == 5);
        CHECK(scene.parent(nodes[0]) == anchor); // Root
        CHECK(scene.parent(nodes[4]) == anchor); // Sun
        // PanelNode is at (-9, 2, 3) in the asset: 10 m further along +Z here.
        checkNear(origin(scene.worldTransform(nodes[1])), {-9.0f, 2.0f, 13.0f});
        const std::vector<std::pair<u32, NodeHandle>> found = instances();
        REQUIRE(found.size() == 2);
        CHECK(found[0].first == 5);
        CHECK(found[1].first == 6);
        // Destroying the anchor removes the whole asset.
        scene.destroyNode(anchor);
        CHECK(scene.nodeCount() == 0);
        CHECK(scene.meshInstanceCount() == 0);
        CHECK(scene.lightCount() == 0);
    }
}

TEST_CASE("scene::Scene: systemMemoryBytes grows with the nodes, their names and what they place")
{
    Scene scene;
    CHECK(scene.systemMemoryBytes() == 0u);
    const std::string longName(1000, 'n');
    const NodeHandle root = createNode(scene, longName.c_str(), {}, Mat4(1.0f));
    const kay::u64 oneNode = scene.systemMemoryBytes();
    CHECK(oneNode > longName.size() + 3 * sizeof(Mat4));
    static_cast<void>(createNode(scene, "child", root, Mat4(1.0f)));
    const kay::u64 twoNodes = scene.systemMemoryBytes();
    CHECK(twoNodes > oneNode);
    static_cast<void>(scene.createMeshInstance(root, 0));
    kay::assets::Light light;
    light.name = longName;
    static_cast<void>(scene.createLight(root, light));
    CHECK(scene.systemMemoryBytes() > twoNodes + longName.size());
}
