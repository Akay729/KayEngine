// SPDX-License-Identifier: MIT
// Who walks in the game (game::Character), step by step: speeds, jumps, crouching, what carries it, and its
// eyes; and the cameras that look from there.
#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterCameras.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::game::Character;
using kay::game::CharacterInput;
using kay::game::CharacterMovement;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::physics::BodyDesc;
using kay::physics::BodyMotion;
using kay::physics::CollisionLayer;
using kay::physics::CollisionShape;
using kay::scene::Entity;

// A floor at y = 0, and somebody on it at the origin, who looks along -Z.
struct Walk
{
    kay::tests::PhysicsFixture physics;
    kay::scene::Scene scene;
    Entity player;

    explicit Walk(const Vec3& feet = Vec3(0.0f))
    {
        kay::game::registerComponents(scene.world());
        physics.addFloor();
        kay::scene::EntityDesc desc;
        desc.transform = glm::translate(kay::math::Mat4(1.0f), feet);
        player = scene.createEntity(desc);
        kay::game::addCharacter(scene.world(), physics.world, player);
    }

    // A box that stays, or that the physics moves when it has a mass.
    Entity addBox(const Vec3& size, const Vec3& middle, f32 mass = 0.0f,
                  BodyMotion motion = BodyMotion::Static)
    {
        kay::scene::EntityDesc desc;
        desc.transform = glm::translate(kay::math::Mat4(1.0f), middle);
        const Entity box = scene.createEntity(desc);
        BodyDesc body;
        body.shape = CollisionShape::box(0.5f * size);
        body.motion = mass > 0.0f ? BodyMotion::Dynamic : motion;
        body.layer = body.motion == BodyMotion::Static ? CollisionLayer::Static : CollisionLayer::Dynamic;
        body.mass = mass > 0.0f ? mass : 1.0f;
        REQUIRE(kay::game::addBody(scene.world(), physics.world, box, body));
        return box;
    }

    [[nodiscard]] Character& character() { return *scene.world().get<Character>(player); }
    [[nodiscard]] Vec3 feet() { return scene.world().get<kay::game::Motion>(player)->current().position; }

    void step(const CharacterInput& input)
    {
        kay::game::beginStep(scene.world());
        character().setInput(input);
        kay::game::stepPhysics(scene.world(), physics.world);
    }
    void run(const CharacterInput& input, u32 steps)
    {
        for (u32 i = 0; i < steps; ++i)
        {
            step(input);
        }
    }
};

[[nodiscard]] CharacterInput forward()
{
    CharacterInput input;
    input.move = {0.0f, 1.0f};
    return input;
}

[[nodiscard]] CharacterInput jump()
{
    CharacterInput input;
    input.jump = true;
    return input;
}

} // namespace

TEST_CASE("game::Character: it walks where it looks, runs, crouches and stops")
{
    Walk walk;
    CharacterInput input = forward();
    walk.run(input, 60);
    CHECK(walk.feet().z == doctest::Approx(-3.0f).epsilon(0.06)); // it takes a tenth of a second to start
    CHECK(std::abs(walk.feet().x) < 1e-3f);
    CHECK(walk.character().isOnGround());
    CHECK(glm::length(walk.character().velocity()) == doctest::Approx(3.0f).epsilon(0.01));
    walk.run({}, 10);
    CHECK(glm::length(walk.character().velocity()) < 1e-3f);

    // To the right of who looks along -X is -Z; not faster along a diagonal.
    const auto speed = [&]
    {
        walk.run(input, 20);
        return walk.character().velocity();
    };
    input.yaw = 0.5f * kay::math::kPi;
    input.move = {1.0f, 0.0f};
    CHECK(glm::distance(speed(), Vec3(0.0f, 0.0f, -3.0f)) < 0.02f);
    input.move = {1.0f, 1.0f};
    CHECK(glm::length(speed()) == doctest::Approx(3.0f).epsilon(0.01));
    input.move = {0.0f, 0.5f}; // a stick halfway
    CHECK(glm::distance(speed(), Vec3(-1.5f, 0.0f, 0.0f)) < 0.02f);
    input.move = {0.0f, 1.0f};
    input.run = true;
    CHECK(glm::distance(speed(), Vec3(-5.5f, 0.0f, 0.0f)) < 0.03f);
    input.crouch = true;
    CHECK(glm::distance(speed(), Vec3(-1.5f, 0.0f, 0.0f)) < 0.02f);
    CHECK(walk.character().isCrouched());
    // It has turned towards where it goes, on the shorter side.
    const auto ahead = [&walk]
    {
        return walk.scene.world().get<kay::game::Motion>(walk.player)->current().rotation *
               Vec3(0.0f, 0.0f, -1.0f);
    };
    input.move = {1.0f, 0.0f};
    walk.run(input, 30);
    CHECK(glm::distance(ahead(), Vec3(0.0f, 0.0f, -1.0f)) < 1e-3f);
    // Who sees through its eyes is turned where it looks, walking sideways or standing still.
    input.faceForward = true;
    walk.run(input, 30);
    CHECK(glm::distance(ahead(), Vec3(-1.0f, 0.0f, 0.0f)) < 1e-3f);
    input = {};
    walk.run(input, 30);
    CHECK(glm::distance(ahead(), Vec3(-1.0f, 0.0f, 0.0f)) < 1e-3f);
    input.faceForward = true;
    walk.run(input, 30);
    CHECK(glm::distance(ahead(), Vec3(0.0f, 0.0f, -1.0f)) < 1e-3f);
}

TEST_CASE("game::Character: it jumps as high as it should, and only from the ground")
{
    Walk walk;
    walk.run({}, 2);
    f32 highest = 0.0f;
    u32 steps = 0;
    walk.step(jump());
    CHECK_FALSE(walk.character().isOnGround());
    while (!walk.character().isOnGround() && steps < 200)
    {
        // Asked for again in the air: nothing happens.
        walk.step(steps == 20 ? jump() : CharacterInput{});
        highest = std::max(highest, walk.feet().y);
        ++steps;
    }
    CHECK(highest == doctest::Approx(1.0f).epsilon(0.03));
    // Up and down: twice the root of 2h/g.
    CHECK(static_cast<f32>(steps) / 60.0f == doctest::Approx(0.9f).epsilon(0.05));
    CHECK(std::abs(walk.feet().y) < 0.03f);

    // A little before landing: it jumps again as soon as it can.
    walk.step(jump());
    while (walk.feet().y > 0.3f || walk.character().velocity().y > 0.0f)
    {
        walk.step({});
    }
    walk.step(jump());
    f32 again = 0.0f;
    for (u32 i = 0; i < 40; ++i)
    {
        walk.step({});
        again = std::max(again, walk.feet().y);
    }
    CHECK(again > 0.9f);

    // Under a ceiling it comes down at once.
    walk.run({}, 60);
    walk.addBox({4.0f, 0.2f, 4.0f}, {0.0f, 2.2f, 0.0f}); // from y = 2.1
    walk.step(jump());
    walk.run({}, 7);
    CHECK(walk.character().velocity().y < 0.0f);
    CHECK(walk.feet().y < 0.31f);
}

TEST_CASE("game::Character: it jumps a little after an edge, and not later")
{
    for (const u32 late : {3u, 12u})
    {
        CAPTURE(late);
        Walk walk({0.0f, 2.0f, 0.0f});
        walk.addBox({2.0f, 2.0f, 2.0f}, {0.0f, 1.0f, 0.0f}); // as far as z = -1
        walk.run({}, 5);
        REQUIRE(walk.character().isOnGround());
        u32 steps = 0;
        do
        {
            walk.step(forward());
            ++steps;
        } while (walk.character().isOnGround() && steps < 100);
        REQUIRE(steps < 100);
        walk.run(forward(), late - 1);
        CharacterInput input = forward();
        input.jump = true;
        walk.step(input);
        CHECK((walk.character().velocity().y > 3.0f) == (late < 6));
        walk.run(forward(), 90);
        CHECK(walk.character().isOnGround());
        CHECK(std::abs(walk.feet().y) < 0.03f);
    }
}

TEST_CASE("game::Character: it jumps on a crate")
{
    Walk walk;
    walk.addBox({2.0f, 0.9f, 1.0f}, {0.0f, 0.45f, -1.5f});
    walk.run(forward(), 60); // against it
    CHECK(walk.feet().z > -0.75f);
    CharacterInput input = forward();
    input.jump = true;
    walk.step(input);
    u32 steps = 0;
    while (!walk.character().isOnGround() && steps < 100)
    {
        walk.step(forward());
        ++steps;
    }
    CHECK(walk.feet().y == doctest::Approx(0.9f).epsilon(0.03));
}

TEST_CASE("game::Character: it stays down where the ceiling is low")
{
    Walk low;
    low.addBox({4.0f, 1.0f, 2.0f}, {0.0f, 1.8f, -3.0f}); // 1.3 m high, from z = -2 to -4
    low.run(forward(), 120);
    CHECK(low.feet().z > -2.0f);
    CharacterInput input = forward();
    input.crouch = true;
    low.run(input, 60);
    CHECK(low.feet().z < -2.2f);
    // Up again: not here, but as soon as it is out.
    low.run({}, 30);
    CHECK(low.character().isCrouched());
    CHECK(low.character().eyes(1.0f).y - low.feet().y == doctest::Approx(0.95f).epsilon(0.02));
    low.run(forward(), 150);
    CHECK_FALSE(low.character().isCrouched());
    CHECK(low.character().eyes(1.0f).y == doctest::Approx(1.65f).epsilon(0.02));
}

TEST_CASE("game::Character: the frame rate does not change where it goes")
{
    // It goes around, jumps, pushes a crate and climbs a step, as the time of the game says.
    const auto run = [](u64 framesPerSecond)
    {
        Walk walk;
        walk.addBox(Vec3(0.5f), {0.3f, 0.25f, -2.0f}, 10.0f);
        walk.addBox({3.0f, 0.25f, 2.0f}, {0.0f, 0.125f, -5.0f});
        kay::game::FixedStepClock clock;
        kay::game::TimeControl time;
        const u64 frame = 1'000'000'000 / framesPerSecond;
        u32 step = 0;
        while (step < 240)
        {
            for (u32 count = clock.advance(frame, time); count > 0 && step < 240; --count, ++step)
            {
                CharacterInput input = forward();
                input.yaw = 0.4f * std::sin(static_cast<f32>(step) * 0.03f);
                input.run = step > 100;
                input.jump = step == 150;
                walk.step(input);
            }
        }
        return walk.feet();
    };
    const Vec3 slow = run(30);
    CHECK(slow.z < -5.0f);
    CHECK((slow == run(144)));
    CHECK((slow == run(60)));
}

TEST_CASE("game::Character: its eyes go smoothly up a step, and between two steps of the game")
{
    Walk walk;
    walk.addBox({3.0f, 0.25f, 6.0f}, {0.0f, 0.125f, -4.0f}); // from z = -1
    f32 fastest = 0.0f;
    f32 fastestFeet = 0.0f;
    for (u32 i = 0; i < 90; ++i)
    {
        const f32 eyes = walk.character().eyes(1.0f).y;
        const f32 feet = walk.feet().y;
        walk.step(forward());
        fastest = std::max(fastest, std::abs(walk.character().eyes(1.0f).y - eyes));
        fastestFeet = std::max(fastestFeet, std::abs(walk.feet().y - feet));
        // From where they were to where they are.
        CHECK(walk.character().eyes(0.0f).y == doctest::Approx(eyes));
    }
    CHECK(walk.feet().y == doctest::Approx(0.25f).epsilon(0.05));
    CAPTURE(fastestFeet);
    CHECK(fastest < 0.6f * fastestFeet);
    CHECK(walk.character().eyes(1.0f).y == doctest::Approx(1.9f).epsilon(0.01));
}

TEST_CASE("game::Character: a platform carries it")
{
    Walk walk({0.0f, 0.4f, 0.0f});
    const Entity platform = walk.addBox({2.0f, 0.4f, 2.0f}, {0.0f, 0.2f, 0.0f}, 0.0f, BodyMotion::Kinematic);
    auto& motion = *walk.scene.world().get<kay::game::Motion>(platform);
    for (u32 i = 0; i < 120; ++i)
    {
        kay::game::beginStep(walk.scene.world());
        kay::math::Pose pose = motion.current();
        pose.position += Vec3(1.0f, 0.5f, 0.0f) * kay::game::kStepSeconds;
        motion.move(pose);
        kay::game::stepPhysics(walk.scene.world(), walk.physics.world);
    }
    CHECK(motion.current().position.x == doctest::Approx(2.0f).epsilon(0.01));
    CHECK(glm::distance(walk.feet(), motion.current().position + Vec3(0.0f, 0.2f, 0.0f)) < 0.05f);
    CHECK(walk.character().isOnGround());
}

TEST_CASE("game::Character: it pushes a crate")
{
    Walk push;
    const Entity crate = push.addBox(Vec3(0.6f), {0.0f, 0.3f, -1.5f}, 15.0f);
    push.run(forward(), 90);
    CHECK(push.scene.world().get<kay::game::Motion>(crate)->current().position.z < -2.5f);
    CHECK(push.feet().z < -1.8f);
}

TEST_CASE("game::Character: its footsteps, on what it walks on, and its landings")
{
    Walk walk;
    const kay::physics::SurfaceId wood = kay::physics::surfaceId("wood");
    BodyDesc rug; // from two meters ahead on
    rug.shape = CollisionShape::box({5.0f, 0.005f, 4.0f}, Vec3(0.0f), wood);
    rug.pose.position = {0.0f, 0.005f, -6.0f};
    REQUIRE(walk.physics.world.createBody(rug).isValid());
    std::vector<kay::game::Footstep> steps;
    const auto run = [&](CharacterInput input, u32 count)
    {
        steps.clear();
        for (u32 i = 0; i < count; ++i)
        {
            walk.step(input);
            input.jump = false;
            if (const auto& footstep = walk.character().footstep())
            {
                steps.push_back(*footstep);
            }
        }
    };
    CharacterInput input;
    run(input, 60);
    CHECK(steps.empty());

    // Two seconds at 3 m/s, a foot every 1.3 meters, the first after half of it.
    input = forward();
    run(input, 120);
    REQUIRE(steps.size() == 5);
    CHECK((steps[0].surface == kay::physics::SurfaceId::None));
    CHECK((steps[4].surface == wood));
    CHECK(steps[4].speed == doctest::Approx(3.0f).epsilon(0.02));
    CHECK_FALSE(steps[4].landing);
    CHECK(steps[0].position.z == doctest::Approx(-0.65f).epsilon(0.15));
    CHECK(steps[4].position.z - steps[3].position.z == doctest::Approx(-1.3f).epsilon(0.1));

    // A jump on the spot: nothing in the air, then both feet, as fast as a fall of a meter.
    run(CharacterInput{}, 30);
    input = CharacterInput{};
    input.jump = true;
    run(input, 120);
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].landing);
    CHECK((steps[0].surface == wood));
    CHECK(steps[0].speed == doctest::Approx(4.43f).epsilon(0.05));
}

TEST_CASE("game::Character: going down stairs it puts its feet down, and never lands")
{
    Walk walk({0.0f, 1.6f, 3.0f});
    walk.addBox({2.0f, 1.6f, 2.0f}, {0.0f, 0.8f, 3.0f});
    for (u32 i = 0; i < 7; ++i)
    {
        const f32 height = 0.2f * static_cast<f32>(7 - i);
        walk.addBox({2.0f, height, 0.3f}, {0.0f, 0.5f * height, 1.85f - 0.3f * static_cast<f32>(i)});
    }
    u32 footsteps = 0;
    for (u32 i = 0; i < 120; ++i)
    {
        walk.step(forward());
        if (const auto& footstep = walk.character().footstep())
        {
            ++footsteps;
            CHECK_FALSE(footstep->landing);
        }
    }
    CHECK(footsteps >= 4);
    CHECK(std::abs(walk.character().body().position().y) < 0.03f);
}

TEST_CASE("game::findStandingPlace: on the floor, beside what is in the way, or nowhere")
{
    Walk walk({5.0f, 0.0f, 5.0f});
    const kay::physics::CharacterDesc body;
    const auto find = [&](const Vec3& from)
    {
        return kay::game::findStandingPlace(walk.physics.world, body, from);
    };
    std::optional<Vec3> feet = find({0.0f, 1.6f, 0.0f});
    REQUIRE(feet.has_value());
    CHECK(glm::length(*feet) < 0.01f);
    // A shelf with too little room above, and under it too.
    walk.addBox({1.0f, 0.1f, 1.0f}, {0.0f, 1.2f, 0.0f});
    walk.addBox({1.0f, 0.1f, 1.0f}, {0.0f, 2.2f, 0.0f});
    feet = find({0.0f, 1.6f, 0.0f});
    REQUIRE(feet.has_value());
    CHECK(std::abs(feet->y) < 0.01f);
    CHECK(glm::length(*feet) > 0.75f);
    CHECK(glm::length(*feet) < 1.5f);
    // Beyond the floor.
    CHECK_FALSE(find({30.0f, 1.6f, 0.0f}).has_value());
}

TEST_CASE("game::Character: its steps allocate no memory")
{
    Walk walk;
    walk.addBox({3.0f, 0.2f, 2.0f}, {0.0f, 0.1f, -2.0f});
    CharacterInput input = forward();
    walk.run(input, 10);
    const kay::tests::AllocationCounter allocations;
    for (u32 i = 0; i < 120; ++i)
    {
        input.yaw = static_cast<f32>(i) * 0.05f;
        input.jump = i == 50;
        input.crouch = false;
        walk.step(input);
    }
    CHECK(allocations.count() == 0);
}

TEST_CASE("game::turnCamera: to the right and up, and never upside down")
{
    kay::scene::Camera camera;
    kay::game::turnCamera(camera, {0.5f, 0.2f});
    CHECK(camera.yaw == doctest::Approx(-0.5f));
    CHECK(camera.pitch == doctest::Approx(0.2f));
    kay::game::turnCamera(camera, {3.0f, 5.0f});
    CHECK(camera.yaw == doctest::Approx(2.0f * kay::math::kPi - 3.5f));
    CHECK(camera.pitch == kay::scene::kMaxPitch);
}

TEST_CASE("game::ThirdPersonCamera: behind the eyes, and closer when a wall is there")
{
    Walk walk;
    kay::scene::Camera camera;
    kay::game::ThirdPersonCamera behind;
    kay::game::ThirdPersonView view;
    view.distance = 3.0f;
    view.height = 0.3f;
    const Vec3 eyes = walk.character().eyes(1.0f); // the character itself is not in the way
    constexpr f32 kFrame = 1.0f / 60.0f;
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(glm::distance(camera.position, eyes + Vec3(0.0f, 0.3f, 3.0f)) < 1e-3f);

    // A wall 2 m behind: the camera stays on this side of it, by its radius, at once.
    const Entity wall = walk.addBox({6.0f, 6.0f, 0.2f}, {0.0f, 3.0f, 2.1f});
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(camera.position.z == doctest::Approx(2.0f - view.radius).epsilon(0.02));
    // At an angle too.
    camera.yaw = 0.7f;
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(camera.position.z < 2.0f - view.radius + 0.02f);
    CHECK(camera.position.x > 1.0f);
    camera.yaw = 0.0f;
    behind.update(camera, eyes, walk.physics.world, view, kFrame);

    // The wall goes away: back slowly, and all the way.
    walk.scene.world().destroy(wall);
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(camera.position.z > 1.8f);
    CHECK(camera.position.z < 2.2f);
    f32 before = camera.position.z;
    for (u32 i = 0; i < 60; ++i)
    {
        behind.update(camera, eyes, walk.physics.world, view, kFrame);
        CHECK(camera.position.z >= before);
        before = camera.position.z;
    }
    CHECK(camera.position.z == doctest::Approx(3.0f).epsilon(0.01));

    // Looking up from the floor: the camera stays above it.
    camera.pitch = 1.0f;
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(camera.position.y > view.radius - 0.02f);
    // As far as it can be at once, when the view changes.
    camera.pitch = 0.0f;
    behind.restart();
    behind.update(camera, eyes, walk.physics.world, view, kFrame);
    CHECK(glm::distance(camera.position, eyes + Vec3(0.0f, 0.3f, 3.0f)) < 1e-3f);
}
