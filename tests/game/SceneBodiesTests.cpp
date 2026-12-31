// SPDX-License-Identifier: MIT
// The bodies of the meshes of a scene, and the shapes that the game reads as kay-cook has made them.
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneBodies.h"
#include "kay/import/CollisionBuilder.h"
#include "kay/import/CookedWriter.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Components.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::f32;
using kay::Guid;
using kay::u32;
using kay::usize;
using kay::game::addMeshBodies;
using kay::game::Body;
using kay::game::Motion;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::physics::BodyMotion;
using kay::physics::CollisionShape;
using kay::physics::MeshShapes;
using kay::scene::Entity;
using kay::scene::MeshInstance;
using kay::scene::Scene;

// A roof of two slopes, 2 m wide and 1 m high, open below, and the box around it.
[[nodiscard]] MeshShapes roof()
{
    const std::vector<Vec3> positions{{-1.0f, 0.0f, -1.0f}, {0.0f, 1.0f, -1.0f}, {1.0f, 0.0f, -1.0f},
                                      {-1.0f, 0.0f, 1.0f},  {0.0f, 1.0f, 1.0f},  {1.0f, 0.0f, 1.0f}};
    const std::vector<u32> indices{0, 3, 1, 3, 4, 1, 1, 4, 2, 4, 5, 2};
    std::optional<CollisionShape> surface = CollisionShape::mesh(positions, indices);
    REQUIRE(surface.has_value());
    return {std::move(*surface), CollisionShape::box({1.0f, 0.5f, 1.0f}, {0.0f, 0.5f, 0.0f})};
}

[[nodiscard]] Entity addMesh(Scene& scene, const Vec3& position, u32 mesh)
{
    kay::scene::EntityDesc desc;
    desc.transform = glm::translate(Mat4(1.0f), position);
    const Entity entity = scene.createEntity(desc);
    scene.world().add(entity, MeshInstance(mesh));
    return entity;
}

// How high a ray from above meets something at (x, 0).
[[nodiscard]] f32 heightAt(const kay::physics::PhysicsWorld& world, f32 x)
{
    const auto hit = world.castRay({x, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 20.0f);
    return hit ? hit->position.y : -1.0f;
}

} // namespace

TEST_CASE("game::addMeshBodies: what stands still gets the surface, what moves the solid")
{
    kay::tests::PhysicsFixture physics;
    Scene scene;
    kay::game::registerComponents(scene.world());
    // The meshes of another asset come first in the list of the program, and one has no shapes.
    constexpr u32 kFirstMesh = 5;
    const std::vector<MeshShapes> shapes{roof(), MeshShapes{}};
    const Entity still = addMesh(scene, Vec3(0.0f), kFirstMesh);
    const Entity moving = addMesh(scene, Vec3(5.0f, 0.0f, 0.0f), kFirstMesh);
    scene.world().add(moving, Motion(glm::translate(Mat4(1.0f), Vec3(5.0f, 0.0f, 0.0f))));
    const Entity shapeless = addMesh(scene, Vec3(0.0f), kFirstMesh + 1);
    const Entity before = addMesh(scene, Vec3(0.0f), kFirstMesh - 1);
    const Entity after = addMesh(scene, Vec3(0.0f), kFirstMesh + 2);

    CHECK(addMeshBodies(scene.world(), physics.world, shapes, kFirstMesh) == 2u);
    REQUIRE(scene.world().has<Body>(still));
    CHECK((scene.world().get<Body>(still)->motion() == BodyMotion::Static));
    REQUIRE(scene.world().has<Body>(moving));
    CHECK((scene.world().get<Body>(moving)->motion() == BodyMotion::Kinematic));
    CHECK_FALSE(scene.world().has<Body>(shapeless));
    CHECK_FALSE(scene.world().has<Body>(before));
    CHECK_FALSE(scene.world().has<Body>(after));
    // Half way down the slope, and on top of the box.
    CHECK(heightAt(physics.world, 0.5f) == doctest::Approx(0.5f));
    CHECK(heightAt(physics.world, 5.5f) == doctest::Approx(1.0f));

    // Those that have one keep it.
    CHECK(addMeshBodies(scene.world(), physics.world, shapes, kFirstMesh) == 0u);
    CHECK(physics.world.stats().bodyCount == 2u);
}

TEST_CASE("game::addMovableBodies: what has a mass moves when it is touched, with what follows it")
{
    kay::tests::PhysicsFixture physics;
    physics.addFloor();
    Scene scene;
    kay::game::registerComponents(scene.world());
    // A pot with its plant, a table, and a crate that the game moves on its own.
    kay::assets::SceneAsset asset;
    asset.meshes.resize(2);
    const auto addNode =
        [&asset](const Vec3& position, u32 mesh, f32 mass, u32 parent = kay::assets::kNoIndex)
    {
        kay::assets::Node& node = asset.nodes.emplace_back();
        node.localTransform = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f,       1.0f,       0.0f,       0.0f,
                               0.0f, 0.0f, 1.0f, 0.0f, position.x, position.y, position.z, 1.0f};
        node.mesh = mesh;
        node.mass = mass;
        node.parent = parent;
    };
    addNode({0.0f, 0.0f, 0.0f}, 0, 10.0f);
    addNode({0.0f, 1.0f, 0.0f}, 1, 0.0f, 0);
    addNode({5.0f, 0.0f, 0.0f}, 0, 0.0f);
    addNode({-5.0f, 0.0f, 0.0f}, 0, 10.0f);
    addNode({9.0f, 0.0f, 0.0f}, 1, 10.0f); // its mesh has no shapes
    const std::vector<Entity> entities = scene.addAsset(asset);
    scene.world().add(entities[3], Motion(glm::translate(Mat4(1.0f), Vec3(-5.0f, 0.0f, 0.0f))));
    std::vector<MeshShapes> shapes{roof(), MeshShapes{}};

    CHECK(kay::game::addMovableBodies(scene.world(), physics.world, asset.nodes, entities, shapes) == 1u);
    shapes[1] = roof(); // the plant could have a body, but it has none of its own
    CHECK(addMeshBodies(scene.world(), physics.world, shapes) == 3u);
    const auto motionOf = [&](usize node)
    {
        const Body* const body = scene.world().get<Body>(entities[node]);
        REQUIRE(body != nullptr);
        return body->motion();
    };
    CHECK((motionOf(0) == BodyMotion::Dynamic));
    CHECK_FALSE(scene.world().has<Body>(entities[1]));
    CHECK((motionOf(2) == BodyMotion::Static));
    CHECK((motionOf(3) == BodyMotion::Kinematic));

    const auto step = [&](u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            kay::game::beginStep(scene.world());
            kay::game::stepPhysics(scene.world(), physics.world);
        }
        kay::game::interpolateMotion(scene.world(), 1.0f);
        scene.updateTransforms();
        return Vec3(scene.world().get<kay::scene::WorldTransform>(entities[1])->matrix()[3]);
    };
    CHECK(glm::length(step(30) - Vec3(0.0f, 1.0f, 0.0f)) == 0.0f);
    CHECK(physics.world.stats().activeBodyCount == 0u);
    physics.world.addImpulse(scene.world().get<Body>(entities[0])->id(), {30.0f, 0.0f, 0.0f});
    const Vec3 plant = step(60);
    CHECK(plant.x > 0.3f); // it goes with its pot
    CHECK(plant.y == doctest::Approx(1.0f).epsilon(0.02));
}

TEST_CASE("game::loadCollision: the shapes of a cooked scene, and nothing for those that cannot be read")
{
    kay::tests::PhysicsFixture physics;
    const kay::tests::ScratchDirectory folder("kay-scene-bodies");
    kay::io::FileSystem files;
    REQUIRE(files.mount("content", folder.path()));

    // A good one, one of a mesh without a surface, one of another version of Jolt, and one that is not there.
    kay::assets::CookedScene scene;
    for (u32 i = 0; i < 4; ++i)
    {
        scene.meshes.push_back(Guid{0, i + 1});
        scene.asset.meshes.emplace_back().name = "Mesh " + std::to_string(i);
    }
    const auto write = [&](u32 mesh, const kay::assets::CookedCollision& collision)
    {
        const std::string name = kay::assets::cookedFileName(
            kay::assets::cookedCollisionGuid(scene.meshes[mesh]), kay::assets::CookedKind::Collision);
        REQUIRE(kay::writeBinaryFile(folder.path() / name, kay::import::writeCookedCollision(collision, {})));
    };
    kay::assets::CookedCollision collision = kay::import::saveCollision(roof());
    write(0, collision);
    ++collision.format;
    write(2, collision);
    write(1, kay::import::saveCollision(MeshShapes{}));

    const kay::tests::ExpectedErrors expectedErrors;
    const std::vector<MeshShapes> shapes = kay::game::loadCollision(files, "content:", scene);
    REQUIRE(shapes.size() == 4u);
    REQUIRE(shapes[0].surface.isValid());
    CHECK(shapes[0].surface.triangleCount() == 4u);
    REQUIRE(shapes[0].solid.isValid());
    CHECK(shapes[0].solid.volume() == doctest::Approx(4.0f));
    for (u32 i = 1; i < 4; ++i)
    {
        CHECK_FALSE(shapes[i].surface.isValid());
        CHECK_FALSE(shapes[i].solid.isValid());
    }
}
