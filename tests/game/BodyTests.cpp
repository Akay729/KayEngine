// SPDX-License-Identifier: MIT
// The entities with a body in the physics: who moves whom, and what stays when one of them goes.
#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "ScopedLogLevel.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::game::addBody;
using kay::game::Body;
using kay::game::entityOf;
using kay::game::kStepSeconds;
using kay::game::Motion;
using kay::math::Mat4;
using kay::math::Pose;
using kay::math::Vec3;
using kay::physics::BodyDesc;
using kay::physics::BodyMotion;
using kay::physics::CollisionLayer;
using kay::physics::CollisionShape;
using kay::scene::Entity;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::scene::WorldTransform;

// A scene over a physical world with a floor at y = 0. The scene goes first: its bodies are in that world.
struct Game
{
    kay::tests::PhysicsFixture physics;
    Scene scene;

    Game()
    {
        static_cast<void>(physics.addFloor());
        kay::game::registerComponents(scene.world());
    }

    [[nodiscard]] Entity createAt(const Mat4& transform, Entity parent = {})
    {
        kay::scene::EntityDesc desc;
        desc.transform = transform;
        desc.parent = parent;
        return scene.createEntity(desc);
    }
    [[nodiscard]] Entity createAt(const Vec3& position)
    {
        return createAt(glm::translate(Mat4(1.0f), position));
    }
    // A cube with sides of 1 meter.
    [[nodiscard]] bool addCube(Entity entity, BodyMotion motion)
    {
        BodyDesc desc;
        desc.shape = CollisionShape::box(Vec3(0.5f));
        desc.motion = motion;
        desc.layer = motion == BodyMotion::Static ? CollisionLayer::Static : CollisionLayer::Dynamic;
        return addBody(scene.world(), physics.world, entity, desc);
    }
    // A step of the game, in which `entity`, when it is valid, goes by `way`.
    void step(Entity entity = {}, const Vec3& way = Vec3(0.0f))
    {
        kay::game::beginStep(scene.world());
        if (entity.isValid())
        {
            auto* const motion = scene.world().get<Motion>(entity);
            Pose next = motion->current();
            next.position += way;
            motion->move(next);
        }
        kay::game::stepPhysics(scene.world(), physics.world);
    }
    [[nodiscard]] Vec3 positionOf(Entity entity) const
    {
        return Vec3(kay::game::worldMatrix(scene.world(), entity)[3]);
    }
    [[nodiscard]] Vec3 bodyPositionOf(Entity entity) const
    {
        return physics.world.pose(scene.world().get<Body>(entity)->id()).position;
    }
    // The bodies, without the floor.
    [[nodiscard]] u32 bodyCount() const { return physics.world.stats().bodyCount - 1; }
};

[[nodiscard]] f32 distance(const Vec3& a, const Vec3& b)
{
    return glm::distance(a, b);
}

} // namespace

TEST_CASE("game::Body: the entity of a dynamic body falls with it, and stands still once it sleeps")
{
    Game game;
    // Twice as large: its shape is too.
    const Entity cube = game.createAt(glm::translate(Mat4(1.0f), Vec3(1.0f, 3.0f, 0.0f)) *
                                      glm::scale(Mat4(1.0f), Vec3(2.0f)));
    REQUIRE(game.addCube(cube, BodyMotion::Dynamic));
    REQUIRE(game.scene.world().has<Motion>(cube));

    for (u32 i = 0; i < 20; ++i)
    {
        game.step();
    }
    const auto* const motion = game.scene.world().get<Motion>(cube);
    CHECK(motion->current().position.y < 3.0f);
    CHECK(motion->current().position.y < motion->previous().position.y);
    CHECK((motion->current().scale == Vec3(2.0f)));

    for (u32 i = 0; i < 200; ++i)
    {
        game.step();
    }
    CHECK_FALSE(game.physics.world.isActive(game.scene.world().get<Body>(cube)->id()));
    CHECK(distance(game.positionOf(cube), Vec3(1.0f, 1.0f, 0.0f)) < 0.03f);
    CHECK((game.bodyPositionOf(cube) == motion->current().position));

    // Nothing for the scene to compute again.
    kay::game::interpolateMotion(game.scene.world(), 0.5f);
    game.scene.updateTransforms();
    game.step();
    kay::game::interpolateMotion(game.scene.world(), 0.5f);
    game.scene.updateTransforms();
    CHECK_FALSE(game.scene.world().get<WorldTransform>(cube)->moved());
}

TEST_CASE("game::Body: a kinematic body follows its entity, pushes the others and stops with it")
{
    Game game;
    const Entity pusher = game.createAt(Vec3(-2.0f, 0.5f, 0.0f));
    const Entity cube = game.createAt(Vec3(0.0f, 0.5f, 0.0f));
    REQUIRE(game.addCube(pusher, BodyMotion::Kinematic));
    REQUIRE(game.addCube(cube, BodyMotion::Dynamic));

    // 3 m at 2 m/s: the cube, a meter away, goes along for the last two.
    const Vec3 way(2.0f * kStepSeconds, 0.0f, 0.0f);
    for (u32 i = 0; i < 90; ++i)
    {
        game.step(pusher, way);
        CHECK(distance(game.bodyPositionOf(pusher), game.positionOf(pusher)) < 1e-4f);
    }
    CHECK(game.positionOf(pusher).x == doctest::Approx(1.0f));
    CHECK(game.positionOf(cube).x > 1.95f);

    const Vec3 end = game.bodyPositionOf(pusher);
    for (u32 i = 0; i < 30; ++i)
    {
        game.step();
    }
    CHECK(distance(game.bodyPositionOf(pusher), end) < 1e-4f);
}

TEST_CASE("game::Body: a platform carries what is on it")
{
    Game game;
    const Entity platform = game.createAt(Vec3(0.0f, 1.0f, 0.0f));
    const Entity cube = game.createAt(Vec3(0.0f, 2.0f, 0.0f));
    REQUIRE(game.addCube(platform, BodyMotion::Kinematic));
    REQUIRE(game.addCube(cube, BodyMotion::Dynamic));
    const Vec3 way(0.0f, 0.5f * kStepSeconds, 0.5f * kStepSeconds);
    for (u32 i = 0; i < 120; ++i)
    {
        game.step(platform, way);
    }
    CHECK(distance(game.positionOf(platform), Vec3(0.0f, 2.0f, 1.0f)) < 1e-3f);
    CHECK(distance(game.positionOf(cube), Vec3(0.0f, 3.0f, 1.0f)) < 0.1f);
}

TEST_CASE("game::Body: a kinematic body goes where the parent of its entity takes it")
{
    Game game;
    const Entity cart = game.createAt(Vec3(0.0f, 2.0f, 0.0f));
    game.scene.world().add(cart, Motion(game.scene.world().get<Transform>(cart)->matrix()));
    const Entity load = game.createAt(glm::translate(Mat4(1.0f), Vec3(0.0f, 1.0f, 0.0f)), cart);
    REQUIRE(game.addCube(load, BodyMotion::Kinematic));
    CHECK((game.scene.world().parent(load) == cart));
    for (u32 i = 0; i < 60; ++i)
    {
        game.step(cart, Vec3(kStepSeconds, 0.0f, 0.0f));
    }
    // No updateTransforms in between: the steps do not depend on the frames.
    CHECK(distance(game.bodyPositionOf(load), Vec3(1.0f, 3.0f, 0.0f)) < 1e-3f);
}

TEST_CASE("game::Body: the entity of a dynamic body leaves its parent without moving")
{
    Game game;
    const Entity table = game.createAt(glm::translate(Mat4(1.0f), Vec3(2.0f, 1.0f, 0.0f)) *
                                       glm::rotate(Mat4(1.0f), 0.5f, Vec3(0.0f, 1.0f, 0.0f)) *
                                       glm::scale(Mat4(1.0f), Vec3(0.5f)));
    const Entity cup = game.createAt(glm::translate(Mat4(1.0f), Vec3(1.0f, 2.0f, 0.0f)), table);
    const Mat4 before = game.scene.world().get<WorldTransform>(cup)->matrix();
    REQUIRE(game.addCube(cup, BodyMotion::Dynamic));
    CHECK_FALSE(game.scene.world().parent(cup).isValid());
    game.scene.updateTransforms();
    const Mat4 after = game.scene.world().get<WorldTransform>(cup)->matrix();
    for (int column = 0; column < 4; ++column)
    {
        CHECK(glm::distance(before[column], after[column]) < 1e-5f);
    }
    // The table can go: the cup is no longer part of it.
    game.scene.world().destroy(table);
    CHECK(game.scene.world().isAlive(cup));
}

TEST_CASE("game::Body: the body goes with its component, and with its entity")
{
    Game game;
    const Entity first = game.createAt(Vec3(-3.0f, 0.5f, 0.0f));
    const Entity second = game.createAt(Vec3(0.0f, 0.5f, 0.0f));
    const Entity third = game.createAt(Vec3(3.0f, 0.5f, 0.0f));
    for (const Entity entity : {first, second, third})
    {
        REQUIRE(game.addCube(entity, BodyMotion::Static));
    }
    CHECK_FALSE(game.scene.world().has<Motion>(first)); // it does not move
    CHECK(game.bodyCount() == 3u);

    // The last component of the array takes the place of the first: its body stays.
    game.scene.world().destroy(first);
    CHECK(game.bodyCount() == 2u);
    CHECK(distance(game.bodyPositionOf(third), Vec3(3.0f, 0.5f, 0.0f)) < 1e-5f);
    game.scene.world().remove<Body>(second);
    CHECK(game.bodyCount() == 1u);
    CHECK_FALSE(game.scene.world().has<Body>(second));
    // Another one in its place.
    REQUIRE(game.addCube(third, BodyMotion::Kinematic));
    CHECK(game.bodyCount() == 1u);
    CHECK((game.scene.world().get<Body>(third)->motion() == BodyMotion::Kinematic));
}

TEST_CASE("game::Body: a query gives back the entity")
{
    Game game;
    const Entity cube = game.createAt(Vec3(0.0f, 0.5f, -3.0f));
    REQUIRE(game.addCube(cube, BodyMotion::Static));
    const std::optional<kay::physics::QueryHit> hit =
        game.physics.world.castRay({0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(hit.has_value());
    CHECK((entityOf(hit->userData) == cube));
    // The floor belongs to nobody.
    const std::optional<kay::physics::QueryHit> floor =
        game.physics.world.castRay({0.0f, 0.5f, 0.0f}, {0.0f, -1.0f, 0.0f}, 10.0f);
    REQUIRE(floor.has_value());
    CHECK_FALSE(entityOf(floor->userData).isValid());
}

TEST_CASE("game::Body: an entity keeps what it had when its body cannot be made")
{
    Game game;
    const Entity entity = game.createAt(Vec3(0.0f, 0.5f, 0.0f));
    REQUIRE(game.addCube(entity, BodyMotion::Static));
    const Entity stretched = game.createAt(glm::scale(Mat4(1.0f), Vec3(1.0f, 2.0f, 1.0f)));
    const kay::tests::ExpectedErrors expectedErrors;
    BodyDesc desc;
    const std::optional<CollisionShape> triangle = CollisionShape::mesh(
        std::initializer_list<Vec3>{Vec3(0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)},
        std::initializer_list<u32>{0, 1, 2});
    REQUIRE(triangle.has_value());
    desc.shape = *triangle;
    desc.motion = BodyMotion::Dynamic; // a mesh cannot move
    CHECK_FALSE(addBody(game.scene.world(), game.physics.world, entity, desc));
    CHECK((game.scene.world().get<Body>(entity)->motion() == BodyMotion::Static));
    CHECK_FALSE(game.scene.world().has<Motion>(entity));
    // A sphere does not become an egg.
    desc.shape = CollisionShape::sphere(0.5f);
    CHECK_FALSE(addBody(game.scene.world(), game.physics.world, stretched, desc));
    CHECK_FALSE(game.scene.world().has<Body>(stretched));
    CHECK(game.bodyCount() == 1u);
}

TEST_CASE("game::Body: a step does not ask for memory")
{
    Game game;
    const Entity pusher = game.createAt(Vec3(-3.0f, 0.5f, 0.0f));
    REQUIRE(game.addCube(pusher, BodyMotion::Kinematic));
    for (u32 i = 0; i < 20; ++i)
    {
        const Entity cube = game.createAt(
            Vec3(0.0f, 0.5f + 1.1f * static_cast<f32>(i % 5), -4.0f + 2.0f * static_cast<f32>(i / 5)));
        REQUIRE(game.addCube(cube, BodyMotion::Dynamic));
    }
    const Vec3 way(kStepSeconds, 0.0f, 0.0f);
    for (u32 i = 0; i < 60; ++i)
    {
        game.step(pusher, way);
    }
    kay::tests::AllocationCounter counter(kay::tests::AllocationCounter::Threads::Every);
    for (u32 i = 0; i < 30; ++i)
    {
        game.step(pusher, way);
    }
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0u, counter.report());
}

TEST_CASE("game::Body: one that is led goes where its entity is moved, and falls again when it is not")
{
    Game game;
    const Entity crate = game.createAt({0.0f, 3.0f, 0.0f});
    REQUIRE(game.addCube(crate, BodyMotion::Dynamic));
    Body& body = *game.scene.world().get<Body>(crate);
    Motion& motion = *game.scene.world().get<Motion>(crate);
    body.setLed(true);
    CHECK(body.isLed());
    CHECK((body.motion() == BodyMotion::Kinematic));
    for (u32 i = 0; i < 30; ++i)
    {
        game.step();
    }
    CHECK(game.positionOf(crate).y == 3.0f);
    for (u32 i = 0; i < 10; ++i)
    {
        game.step(crate, {0.1f, 0.0f, 0.0f});
    }
    CHECK(game.bodyPositionOf(crate).x == doctest::Approx(1.0f));

    // While it stays it sleeps, and it goes again as soon as its entity does.
    for (u32 i = 0; i < 60; ++i)
    {
        game.step();
    }
    CHECK_FALSE(game.physics.world.isActive(body.id()));
    CHECK(game.bodyPositionOf(crate).x == doctest::Approx(1.0f));
    game.step(crate, {0.1f, 0.0f, 0.0f});
    game.step();
    CHECK(game.bodyPositionOf(crate).x == doctest::Approx(1.1f));

    const kay::u8 jumps = motion.jumps();
    Pose place;
    place.position = {-4.0f, 2.0f, 0.0f};
    kay::game::teleport(game.scene.world(), game.physics.world, crate, place);
    CHECK(motion.jumps() == static_cast<kay::u8>(jumps + 1));
    CHECK(motion.previous().position.x == -4.0f);
    CHECK(game.bodyPositionOf(crate).x == doctest::Approx(-4.0f));
    game.step();
    CHECK(distance(game.physics.world.linearVelocity(body.id()), Vec3(0.0f)) < 1e-3f);

    body.setLed(false);
    CHECK((body.motion() == BodyMotion::Dynamic));
    for (u32 i = 0; i < 120; ++i)
    {
        game.step();
    }
    CHECK(game.positionOf(crate).y == doctest::Approx(0.5f).epsilon(0.05));
}
