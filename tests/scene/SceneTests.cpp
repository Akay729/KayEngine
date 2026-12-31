// SPDX-License-Identifier: MIT
// scene::Scene, without a GPU: where the entities are when they and their parents move, what they place, and
// a scene built from the glTF test scene of tests/import/data/ (see make_test_gltf.py).
#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Math.h"
#include "kay/scene/CommandBuffer.h"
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
using kay::scene::Entity;
using kay::scene::EntityDesc;
using kay::scene::LightSource;
using kay::scene::MeshInstance;
using kay::scene::Name;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::scene::WorldTransform;

[[nodiscard]] Mat4 translation(f32 x, f32 y, f32 z)
{
    return glm::translate(Mat4(1.0f), Vec3(x, y, z));
}

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CHECK(actual.x == doctest::Approx(expected.x));
    CHECK(actual.y == doctest::Approx(expected.y));
    CHECK(actual.z == doctest::Approx(expected.z));
}

[[nodiscard]] Entity createEntity(Scene& scene, const char* name, Entity parent, const Mat4& transform)
{
    EntityDesc desc;
    desc.name = name;
    desc.parent = parent;
    desc.transform = transform;
    return scene.createEntity(desc);
}

void move(Scene& scene, Entity entity, const Mat4& transform)
{
    scene.world().get<Transform>(entity)->set(transform);
}

// Where the entity is in the scene, and where it was before the last update.
[[nodiscard]] Vec3 place(const Scene& scene, Entity entity)
{
    return Vec3(scene.world().get<WorldTransform>(entity)->matrix()[3]);
}
[[nodiscard]] Vec3 previousPlace(const Scene& scene, Entity entity)
{
    return Vec3(scene.world().get<WorldTransform>(entity)->previous()[3]);
}

// The entities with a T.
template <typename T>
[[nodiscard]] u32 count(const Scene& scene)
{
    return scene.world().store<T>().size();
}

} // namespace

TEST_CASE("scene::Scene: world transforms follow the hierarchy")
{
    Scene scene;
    const Entity root = createEntity(scene, "Root", {}, translation(1.0f, 0.0f, 0.0f));
    const Entity child = createEntity(scene, "Child", root, translation(0.0f, 2.0f, 0.0f));
    const Entity grandchild = createEntity(scene, "Grandchild", child, translation(0.0f, 0.0f, 3.0f));
    CHECK(count<Transform>(scene) == 3);
    CHECK(scene.world().get<Name>(child)->text == "Child");
    CHECK((scene.world().parent(grandchild) == child));
    CHECK_FALSE(scene.world().parent(root).isValid());
    // A new entity has its world transform at once.
    checkNear(place(scene, grandchild), {1.0f, 2.0f, 3.0f});

    SUBCASE("a moved parent carries its descendants, at the next updateTransforms")
    {
        move(scene, root, translation(10.0f, 0.0f, 0.0f));
        CHECK(scene.world().get<Transform>(root)->matrix() == translation(10.0f, 0.0f, 0.0f));
        // World transforms change only in updateTransforms.
        checkNear(place(scene, grandchild), {1.0f, 2.0f, 3.0f});
        scene.updateTransforms();
        checkNear(place(scene, root), {10.0f, 0.0f, 0.0f});
        checkNear(place(scene, child), {10.0f, 2.0f, 0.0f});
        checkNear(place(scene, grandchild), {10.0f, 2.0f, 3.0f});
    }
    SUBCASE("a turned parent turns its children around it")
    {
        // 90 degrees around +Y: the grandchild's offset along +Z becomes one along +X.
        move(scene, child,
             translation(0.0f, 2.0f, 0.0f) *
                 glm::rotate(Mat4(1.0f), kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f)));
        scene.updateTransforms();
        checkNear(place(scene, grandchild), {4.0f, 2.0f, 0.0f});
    }
    SUBCASE("a moved child leaves its parent where it is")
    {
        move(scene, grandchild, translation(0.0f, 0.0f, -1.0f));
        scene.updateTransforms();
        checkNear(place(scene, child), {1.0f, 2.0f, 0.0f});
        checkNear(place(scene, grandchild), {1.0f, 2.0f, -1.0f});
    }
    SUBCASE("a parent and its grandchild moved together, whichever comes first")
    {
        move(scene, grandchild, translation(0.0f, 0.0f, -1.0f));
        move(scene, root, translation(10.0f, 0.0f, 0.0f));
        scene.updateTransforms();
        checkNear(place(scene, grandchild), {10.0f, 2.0f, -1.0f});
        // A child older than its parent.
        const Entity late = createEntity(scene, "Late", {}, translation(0.0f, 5.0f, 0.0f));
        scene.world().setParent(root, late);
        move(scene, grandchild, translation(0.0f, 0.0f, 4.0f));
        scene.updateTransforms();
        checkNear(place(scene, grandchild), {10.0f, 7.0f, 4.0f});
        checkNear(place(scene, late), {0.0f, 5.0f, 0.0f});
    }
    SUBCASE("an entity created under a parent that has moved since the last update follows it")
    {
        move(scene, root, translation(5.0f, 0.0f, 0.0f));
        const Entity late = createEntity(scene, "Late", root, translation(0.0f, 0.0f, 1.0f));
        scene.updateTransforms();
        checkNear(place(scene, late), {5.0f, 0.0f, 1.0f});
    }
    SUBCASE("a new parent takes the entity and its descendants with it")
    {
        const Entity other = createEntity(scene, "Other", {}, translation(0.0f, 0.0f, 50.0f));
        scene.updateTransforms();
        scene.world().setParent(child, other);
        scene.updateTransforms();
        checkNear(place(scene, child), {0.0f, 2.0f, 50.0f});
        checkNear(place(scene, grandchild), {0.0f, 2.0f, 53.0f});
        scene.world().setParent(child, {});
        scene.updateTransforms();
        checkNear(place(scene, grandchild), {0.0f, 2.0f, 3.0f});
    }
}

TEST_CASE("scene::Scene: updateTransforms touches only the branches that have changed")
{
    Scene scene;
    const Entity root = createEntity(scene, "Root", {}, translation(1.0f, 0.0f, 0.0f));
    const Entity left = createEntity(scene, "Left", root, translation(0.0f, 1.0f, 0.0f));
    const Entity leaf = createEntity(scene, "Leaf", left, translation(0.0f, 0.0f, 1.0f));
    const Entity right = createEntity(scene, "Right", root, translation(0.0f, 2.0f, 0.0f));
    const auto moved = [&]
    {
        std::string names;
        scene.world().each<const Name, const WorldTransform>(
            [&names](const Name& name, const WorldTransform& transform)
            { names += transform.moved() ? name.text + " " : ""; });
        return names;
    };
    scene.updateTransforms();
    CHECK(moved() == "Root Left Leaf Right "); // new ones
    scene.updateTransforms();
    CHECK(moved().empty());
    move(scene, left, translation(0.0f, 3.0f, 0.0f));
    scene.updateTransforms();
    CHECK(moved() == "Left Leaf ");
    move(scene, right, translation(0.0f, 4.0f, 0.0f));
    move(scene, leaf, translation(0.0f, 0.0f, 2.0f));
    scene.updateTransforms();
    CHECK(moved() == "Leaf Right ");
    move(scene, root, translation(2.0f, 0.0f, 0.0f));
    scene.world().destroy(right);
    scene.updateTransforms();
    CHECK(moved() == "Root Left Leaf ");
    checkNear(place(scene, leaf), {2.0f, 3.0f, 2.0f});
}

TEST_CASE("scene::Scene: the previous world transform is the one before the last update")
{
    Scene scene;
    const Entity root = createEntity(scene, "Root", {}, translation(1.0f, 0.0f, 0.0f));
    const Entity child = createEntity(scene, "Child", root, translation(0.0f, 2.0f, 0.0f));
    // A new entity has not moved, before and after its first update.
    checkNear(previousPlace(scene, child), {1.0f, 2.0f, 0.0f});
    scene.updateTransforms();
    checkNear(previousPlace(scene, child), {1.0f, 2.0f, 0.0f});

    // A moved parent: the children were where the parent left them.
    move(scene, root, translation(3.0f, 0.0f, 0.0f));
    scene.updateTransforms();
    checkNear(previousPlace(scene, root), {1.0f, 0.0f, 0.0f});
    checkNear(previousPlace(scene, child), {1.0f, 2.0f, 0.0f});
    checkNear(place(scene, child), {3.0f, 2.0f, 0.0f});

    // One created now, under the moved parent, has not moved; the others stand still at the next update.
    const Entity late = createEntity(scene, "Late", root, translation(0.0f, 0.0f, 1.0f));
    checkNear(previousPlace(scene, late), {3.0f, 0.0f, 1.0f});
    scene.updateTransforms();
    checkNear(previousPlace(scene, late), {3.0f, 0.0f, 1.0f});
    checkNear(previousPlace(scene, root), {3.0f, 0.0f, 0.0f});
    checkNear(previousPlace(scene, child), {3.0f, 2.0f, 0.0f});
}

TEST_CASE("scene::Scene: an entity made with its components alone is placed at the next update")
{
    Scene scene;
    const Entity parent = createEntity(scene, "Parent", {}, translation(0.0f, 1.0f, 0.0f));
    scene.updateTransforms();
    move(scene, parent, translation(0.0f, 2.0f, 0.0f));
    kay::scene::CommandBuffer commands(scene.world());
    const Entity child = commands.create();
    commands.add(child, Transform(translation(3.0f, 0.0f, 0.0f)));
    commands.add(child, MeshInstance(7));
    commands.setParent(child, parent);
    commands.apply();
    CHECK_FALSE(scene.world().has<WorldTransform>(child));
    scene.updateTransforms();
    REQUIRE(scene.world().has<WorldTransform>(child));
    checkNear(place(scene, child), {3.0f, 2.0f, 0.0f});
    checkNear(previousPlace(scene, child), {3.0f, 2.0f, 0.0f}); // it was not there before

    // Without its Transform it is nowhere, and what depends on it is relative to the scene.
    scene.world().remove<Transform>(parent);
    scene.updateTransforms();
    CHECK_FALSE(scene.world().has<WorldTransform>(parent));
    checkNear(place(scene, child), {3.0f, 0.0f, 0.0f});
    // It has one again: its children follow it.
    scene.world().add(parent, Transform(translation(0.0f, 5.0f, 0.0f)));
    scene.updateTransforms();
    checkNear(place(scene, child), {3.0f, 5.0f, 0.0f});
}

TEST_CASE("scene::Scene: instances and lights are where their entity is")
{
    Scene scene;
    const Entity entity = createEntity(scene, "Lamp", {}, translation(0.0f, 3.0f, 0.0f));
    kay::assets::Light spot;
    spot.type = LightType::Spot;
    spot.intensity = 50.0f;
    scene.world().add(entity, MeshInstance(7));
    scene.world().add(entity, LightSource(spot));
    scene.world().get<LightSource>(entity)->light.intensity = 80.0f; // light values change in place

    u32 visited = 0;
    scene.world().each<const MeshInstance, const WorldTransform>(
        [&](Entity found, const MeshInstance& instance, const WorldTransform& transform)
        {
            ++visited;
            CHECK((found == entity));
            CHECK(instance.mesh() == 7);
            checkNear(Vec3(transform.matrix()[3]), {0.0f, 3.0f, 0.0f});
        });
    scene.world().each<const LightSource, const WorldTransform>(
        [&](Entity found, const LightSource& source, const WorldTransform& transform)
        {
            ++visited;
            CHECK((found == entity));
            CHECK(source.light.type == LightType::Spot);
            CHECK(source.light.intensity == 80.0f);
            checkNear(Vec3(transform.matrix()[3]), {0.0f, 3.0f, 0.0f});
        });
    CHECK(visited == 2);

    scene.world().remove<MeshInstance>(entity);
    scene.world().remove<LightSource>(entity);
    CHECK(scene.world().isAlive(entity));
    CHECK(count<MeshInstance>(scene) == 0);
    CHECK(count<LightSource>(scene) == 0);
}

TEST_CASE("scene::Scene: destroying an entity destroys what depends on it")
{
    Scene scene;
    const Entity root = createEntity(scene, "Root", {}, Mat4(1.0f));
    const Entity child = createEntity(scene, "Child", root, Mat4(1.0f));
    const Entity grandchild = createEntity(scene, "Grandchild", child, Mat4(1.0f));
    const Entity sibling = createEntity(scene, "Sibling", root, translation(0.0f, 0.0f, 1.0f));
    scene.world().add(child, MeshInstance(0));
    scene.world().add(grandchild, MeshInstance(1));
    scene.world().add(sibling, MeshInstance(2));
    scene.world().add(grandchild, LightSource(kay::assets::Light{}));
    scene.updateTransforms();

    move(scene, child, translation(1.0f, 0.0f, 0.0f)); // it moves in the frame that destroys it
    scene.world().destroy(child);
    CHECK_FALSE(scene.world().isAlive(child));
    CHECK_FALSE(scene.world().isAlive(grandchild));
    CHECK(scene.world().isAlive(root));
    CHECK(count<Transform>(scene) == 2);
    CHECK(count<WorldTransform>(scene) == 2);
    CHECK(count<LightSource>(scene) == 0);
    REQUIRE(count<MeshInstance>(scene) == 1);
    CHECK(scene.world().get<MeshInstance>(sibling)->mesh() == 2);

    // The rest of the hierarchy keeps working.
    move(scene, root, translation(0.0f, 1.0f, 0.0f));
    scene.updateTransforms();
    checkNear(place(scene, sibling), {0.0f, 1.0f, 1.0f});

    // A new entity does not revive the old handle.
    const Entity added = createEntity(scene, "Added", root, Mat4(1.0f));
    CHECK((added != child));
    CHECK_FALSE(scene.world().isAlive(child));
    CHECK(scene.world().get<Transform>(child) == nullptr);

    // Destroying a root empties the scene: the camera stays.
    scene.world().destroy(root);
    scene.updateTransforms();
    CHECK(count<Transform>(scene) == 0);
    CHECK(count<WorldTransform>(scene) == 0);
    CHECK(count<MeshInstance>(scene) == 0);
    CHECK(scene.world().entityCount() == 1);
    CHECK(scene.camera().nearPlane == kay::scene::Camera{}.nearPlane);
}

TEST_CASE("scene::Scene: addAsset builds the entities, instances and lights of a glTF scene")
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

    SUBCASE("without a parent")
    {
        const std::vector<Entity> entities = scene.addAsset(*asset);
        REQUIRE(entities.size() == asset->nodes.size());
        CHECK(count<Transform>(scene) == 5);
        for (usize i = 0; i < entities.size(); ++i)
        {
            const kay::assets::Node& source = asset->nodes[i];
            CAPTURE(source.name);
            CHECK(scene.world().get<Name>(entities[i])->text == source.name);
            const Entity parent = source.parent == kay::assets::kNoIndex ? Entity{} : entities[source.parent];
            CHECK((scene.world().parent(entities[i]) == parent));
            // The same world transform loadGltf computed.
            const Mat4& world = scene.world().get<WorldTransform>(entities[i])->matrix();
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
        CHECK(count<MeshInstance>(scene) == 2);
        REQUIRE(scene.world().has<MeshInstance>(entities[1]));
        CHECK(scene.world().get<MeshInstance>(entities[1])->mesh() == 0);
        REQUIRE(scene.world().has<MeshInstance>(entities[3]));
        CHECK(scene.world().get<MeshInstance>(entities[3])->mesh() == 1);
        // Lamp (node 2) places the spot light, Sun (node 4) the directional one; the third light of the file
        // is placed by no node.
        CHECK(count<LightSource>(scene) == 2);
        REQUIRE(scene.world().has<LightSource>(entities[2]));
        CHECK(scene.world().get<LightSource>(entities[2])->light.type == LightType::Spot);
        REQUIRE(scene.world().has<LightSource>(entities[4]));
        CHECK(scene.world().get<LightSource>(entities[4])->light.type == LightType::Directional);
    }

    SUBCASE("under an entity, with its meshes numbered from firstMesh")
    {
        const Entity anchor = createEntity(scene, "Anchor", {}, translation(0.0f, 0.0f, 10.0f));
        kay::scene::AssetPlacement placement;
        placement.parent = anchor;
        placement.firstMesh = 5;
        const std::vector<Entity> entities = scene.addAsset(*asset, placement);
        REQUIRE(entities.size() == 5);
        CHECK((scene.world().parent(entities[0]) == anchor)); // Root
        CHECK((scene.world().parent(entities[4]) == anchor)); // Sun
        // PanelNode is at (-9, 2, 3) in the asset: 10 m further along +Z here.
        checkNear(place(scene, entities[1]), {-9.0f, 2.0f, 13.0f});
        CHECK(scene.world().get<MeshInstance>(entities[1])->mesh() == 5);
        CHECK(scene.world().get<MeshInstance>(entities[3])->mesh() == 6);
        // Destroying the anchor removes the whole asset.
        scene.world().destroy(anchor);
        CHECK(count<Transform>(scene) == 0);
        CHECK(count<MeshInstance>(scene) == 0);
        CHECK(count<LightSource>(scene) == 0);
    }
}

TEST_CASE("scene::Scene: systemMemoryBytes grows with the entities, their names and what they place")
{
    Scene scene;
    const kay::u64 empty = scene.systemMemoryBytes();
    const std::string longName(1000, 'n');
    const Entity root = createEntity(scene, longName.c_str(), {}, Mat4(1.0f));
    const kay::u64 oneEntity = scene.systemMemoryBytes();
    CHECK(oneEntity > empty + longName.size() + 3 * sizeof(Mat4));
    static_cast<void>(createEntity(scene, "child", root, Mat4(1.0f)));
    const kay::u64 twoEntities = scene.systemMemoryBytes();
    CHECK(twoEntities > oneEntity);
    scene.world().add(root, MeshInstance(0));
    kay::assets::Light light;
    light.name = longName;
    scene.world().add(root, LightSource(light));
    CHECK(scene.systemMemoryBytes() > twoEntities + longName.size());
}

TEST_CASE("scene::Scene: a frame in which things move, come and go allocates nothing")
{
    Scene scene;
    std::vector<Entity> roots;
    for (u32 i = 0; i < 200; ++i)
    {
        roots.push_back(createEntity(scene, "Root", {}, translation(static_cast<f32>(i), 0.0f, 0.0f)));
        for (u32 j = 0; j < 5; ++j)
        {
            const Entity child = createEntity(scene, "Child", roots.back(), translation(0.0f, 1.0f, 0.0f));
            scene.world().add(child, MeshInstance(j));
        }
    }
    kay::scene::CommandBuffer commands(scene.world());
    Entity guest;
    f32 height = 0.0f;
    const auto frame = [&]
    {
        height += 0.5f;
        for (const Entity root : roots)
        {
            move(scene, root, translation(0.0f, height, 0.0f));
        }
        commands.destroy(guest);
        guest = commands.create();
        commands.add(guest, Transform(translation(1.0f, 0.0f, 0.0f)));
        commands.setParent(guest, roots.front());
        commands.apply();
        scene.updateTransforms();
    };
    frame();
    frame();
    kay::tests::AllocationCounter counter;
    frame();
    frame();
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0, counter.report());
    checkNear(place(scene, guest), {1.0f, height, 0.0f});
}
