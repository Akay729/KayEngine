// SPDX-License-Identifier: MIT
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "PhysicsFixture.h"
#include "kay/physics/Character.h"

using namespace kay;
using math::Vec3;
using physics::BodyDesc;
using physics::BodyId;
using physics::BodyMotion;
using physics::Character;
using physics::CharacterDesc;
using physics::CollisionLayer;
using physics::CollisionShape;
using physics::Ground;
using tests::PhysicsFixture;

namespace
{

constexpr f32 kStep = 1.0f / 60.0f;
constexpr f32 kGravity = 9.81f;
constexpr f32 kWalkSpeed = 3.0f;

// Goes `steps` steps towards `velocity`, falling when nothing is under it, and moves the world with it.
void walk(PhysicsFixture& fixture, Character& character, const Vec3& velocity, u32 steps)
{
    f32 falling = 0.0f;
    for (u32 i = 0; i < steps; ++i)
    {
        const Ground ground = character.ground();
        falling = ground.state == Ground::State::Walkable ? ground.velocity.y : falling - kGravity * kStep;
        Vec3 wanted = velocity + Vec3(0.0f, falling, 0.0f);
        if (ground.state == Ground::State::Walkable)
        {
            wanted += Vec3(ground.velocity.x, 0.0f, ground.velocity.z);
        }
        character.move(wanted, kStep);
        fixture.world.step(kStep);
    }
}

BodyId addBox(PhysicsFixture& fixture, const Vec3& halfExtents, const Vec3& position, f32 mass = 0.0f)
{
    BodyDesc desc;
    desc.shape = CollisionShape::box(halfExtents);
    desc.pose.position = position;
    if (mass > 0.0f)
    {
        desc.motion = BodyMotion::Dynamic;
        desc.layer = CollisionLayer::Dynamic;
        desc.mass = mass;
    }
    return fixture.world.createBody(desc);
}

// A plane that climbs towards +X from x = 0, at `degrees` from the floor.
void addSlope(PhysicsFixture& fixture, f32 degrees)
{
    const f32 angle = math::radians(degrees);
    BodyDesc desc;
    desc.shape = CollisionShape::box({4.0f, 0.5f, 2.0f});
    desc.pose.rotation = glm::angleAxis(angle, Vec3(0.0f, 0.0f, 1.0f));
    // The lower edge of its upper side is on the floor, at the origin.
    desc.pose.position = desc.pose.rotation * Vec3(4.0f, -0.5f, 0.0f);
    REQUIRE(fixture.world.createBody(desc).isValid());
}

bool isWalkable(const Character& character)
{
    return character.ground().state == Ground::State::Walkable;
}

} // namespace

TEST_CASE("physics::Character: a ceiling and a wall do not hold it")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    addBox(fixture, {2.0f, 0.1f, 2.0f}, {0.0f, 2.1f, 0.0f});   // from y = 2
    addBox(fixture, {0.1f, 4.0f, 2.0f}, {-0.45f, 4.0f, 0.0f}); // its side is at x = -0.35
    Character character(fixture.world, {});
    // Up until it touches, and against the wall, then down a little at a time.
    for (u32 i = 0; i < 10; ++i)
    {
        character.move({-1.0f, 2.0f, 0.0f}, kStep);
    }
    const f32 highest = character.position().y;
    CHECK(highest > 0.15f);
    CHECK_FALSE(isWalkable(character));
    for (const f32 x : {-1.0f, 1.0f, 1.0f, 0.0f})
    {
        const f32 before = character.position().y;
        character.move({x, -1.0f, 0.0f}, kStep);
        CHECK(character.position().y == doctest::Approx(before - kStep).epsilon(0.05));
    }
}

TEST_CASE("physics::Character: it stands where it is put and stops at a wall")
{
    PhysicsFixture fixture;
    const BodyId floor = fixture.addFloor();
    addBox(fixture, {0.1f, 2.0f, 5.0f}, {2.1f, 2.0f, 0.0f}); // its side is at x = 2
    CharacterDesc desc;
    desc.userData = 7;
    Character character(fixture.world, desc);
    CHECK(isWalkable(character));
    CHECK((character.ground().body == floor));

    walk(fixture, character, Vec3(0.0f), 30);
    CHECK(glm::length(character.position()) < 0.01f);

    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 30);
    CHECK(character.position().x == doctest::Approx(1.5f).epsilon(0.01));
    CHECK(character.velocity().x == doctest::Approx(kWalkSpeed).epsilon(0.01));
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 60);
    CHECK(character.position().x < 2.0f - desc.radius);
    CHECK(character.position().x > 2.0f - desc.radius - 0.05f);
    CHECK(std::abs(character.velocity().x) < 0.01f);
    CHECK(std::abs(character.position().y) < 0.03f);

    // Against the wall at an angle it goes on along it.
    walk(fixture, character, {kWalkSpeed, 0.0f, kWalkSpeed}, 30);
    CHECK(character.position().z > 1.2f);
}

TEST_CASE("physics::Character: it climbs a low step and not a high one")
{
    for (const auto& [height, climbs] : {std::pair{0.1f, true}, std::pair{0.25f, true}, std::pair{0.3f, true},
                                         std::pair{0.35f, false}, std::pair{0.5f, false}})
    {
        CAPTURE(height);
        PhysicsFixture fixture;
        fixture.addFloor();
        addBox(fixture, {2.0f, 0.5f * height, 2.0f}, {3.0f, 0.5f * height, 0.0f}); // from x = 1
        Character character(fixture.world, {});
        walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 60);
        CHECK((character.position().x > 2.0f) == climbs);
        CHECK(character.position().y == doctest::Approx(climbs ? height : 0.0f).epsilon(0.03));
        CHECK(isWalkable(character));
        if (climbs)
        {
            // And down again, without taking off: only over the edge itself nothing is under it.
            u32 inTheAir = 0;
            for (u32 i = 0; i < 60; ++i)
            {
                walk(fixture, character, {-kWalkSpeed, 0.0f, 0.0f}, 1);
                inTheAir += isWalkable(character) ? 0u : 1u;
            }
            CHECK(inTheAir <= 3u);
            CHECK(std::abs(character.position().y) < 0.03f);
        }
    }
}

TEST_CASE("physics::Character: it climbs a gentle slope and slides down a steep one")
{
    {
        PhysicsFixture fixture;
        fixture.addFloor();
        addSlope(fixture, 30.0f);
        CharacterDesc desc;
        desc.position = {-1.0f, 0.0f, 0.0f};
        Character character(fixture.world, desc);
        walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 90);
        CHECK(character.position().y > 0.8f);
        CHECK(isWalkable(character));
        // It does not slide when it stops.
        const Vec3 place = character.position();
        walk(fixture, character, Vec3(0.0f), 60);
        CHECK(glm::distance(character.position(), place) < 0.02f);
    }
    {
        PhysicsFixture fixture;
        fixture.addFloor();
        addSlope(fixture, 60.0f);
        CharacterDesc desc;
        desc.position = {-1.0f, 0.0f, 0.0f};
        Character character(fixture.world, desc);
        walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 120);
        CHECK(character.position().y < 0.1f);

        // Dropped on it, it goes down to the floor.
        character.setPosition({1.0f, 1.0f * std::tan(math::radians(60.0f)) + 0.4f, 0.0f});
        walk(fixture, character, Vec3(0.0f), 120);
        CHECK(character.position().x < 0.3f);
        CHECK(character.position().y < 0.1f);
    }
}

TEST_CASE("physics::Character: it falls from an edge and lands")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    addBox(fixture, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}); // its top is at y = 2, as far as x = 1
    CharacterDesc desc;
    desc.position = {0.0f, 2.0f, 0.0f};
    Character character(fixture.world, desc);
    REQUIRE(isWalkable(character));
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 40);
    CHECK((character.ground().state == Ground::State::None));
    CHECK(character.velocity().y < -0.5f);
    walk(fixture, character, Vec3(0.0f), 60);
    CHECK(isWalkable(character));
    CHECK(std::abs(character.position().y) < 0.03f);
}

TEST_CASE("physics::Character: it moves with the platform that carries it")
{
    PhysicsFixture fixture;
    BodyDesc platform;
    platform.shape = CollisionShape::box({1.0f, 0.1f, 1.0f});
    platform.pose.position = {0.0f, -0.1f, 0.0f};
    platform.motion = BodyMotion::Kinematic;
    platform.layer = CollisionLayer::Dynamic;
    platform.userData = 9;
    const BodyId body = fixture.world.createBody(platform);
    Character character(fixture.world, {});
    for (u32 i = 0; i < 120; ++i)
    {
        platform.pose.position += Vec3(1.5f, 0.5f, 0.0f) * kStep;
        fixture.world.moveKinematic(body, platform.pose, kStep);
        walk(fixture, character, Vec3(0.0f), 1);
    }
    // It learns of the speed of the platform one step after it starts.
    CHECK(character.position().x == doctest::Approx(3.0f).epsilon(0.02));
    CHECK(character.position().y == doctest::Approx(1.0f).epsilon(0.03));
    CHECK(character.ground().userData == 9);
    CHECK((character.ground().body == body));
}

TEST_CASE("physics::Character: it pushes a crate, and not one that is too heavy")
{
    // With a force of 300 N, and a friction of half the weight: up to 61 kg. A low crate, on which it also
    // tries to step, and one as high as its chest.
    for (const f32 half : {0.25f, 0.6f})
    {
        for (const auto& [mass, moves] : {std::pair{10.0f, true}, std::pair{50.0f, true},
                                          std::pair{75.0f, false}, std::pair{500.0f, false}})
        {
            CAPTURE(half);
            CAPTURE(mass);
            PhysicsFixture fixture;
            fixture.addFloor();
            const BodyId crate = addBox(fixture, Vec3(half), {1.0f, half, 0.0f}, mass);
            Character character(fixture.world, {});
            walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 60);
            const f32 way = fixture.world.pose(crate).position.x - 1.0f;
            CAPTURE(way);
            CHECK((way > 0.3f) == moves);
            CHECK((way < 0.03f) != moves);
        }
    }
}

TEST_CASE("physics::Character: it knows what it walks on")
{
    PhysicsFixture fixture;
    const physics::SurfaceId wood = physics::surfaceId("wood");
    BodyDesc desc;
    desc.shape = CollisionShape::box({1.0f, 0.5f, 1.0f}, Vec3(0.0f), wood);
    desc.pose.position = {0.0f, -0.5f, 0.0f};
    const BodyId plank = fixture.world.createBody(desc);
    addBox(fixture, {1.0f, 0.5f, 1.0f}, {2.0f, -0.5f, 0.0f});
    Character character(fixture.world, {});
    CHECK((character.ground().surface == wood));
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 40);
    REQUIRE(character.position().x > 1.5f);
    CHECK((character.ground().surface == physics::SurfaceId::None));
    // It can be asked about a ground that is no longer there.
    character.setPosition(Vec3(0.0f));
    fixture.world.destroyBody(plank);
    CHECK((character.ground().surface == physics::SurfaceId::None));
}

TEST_CASE("physics::Character: it bends down, and stands up only where there is room")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    addBox(fixture, {1.0f, 0.1f, 2.0f}, {2.0f, 1.4f, 0.0f}); // from 1.3 meters up, from x = 1 to 3
    Character character(fixture.world, {});
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 60);
    CHECK(character.position().x < 0.8f);

    REQUIRE(character.setHeight(1.1f));
    CHECK(character.height() == 1.1f);
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 30);
    CHECK(character.position().x > 1.5f);
    CHECK_FALSE(character.setHeight(1.8f));
    CHECK(character.height() == 1.1f);
    CHECK(std::abs(character.position().y) < 0.03f);
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 60);
    CHECK(character.setHeight(1.8f));
    CHECK(character.height() == 1.8f);
}

TEST_CASE("physics::Character: the others meet its body")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    CharacterDesc desc;
    desc.position = {0.0f, 0.0f, -3.0f};
    desc.userData = 42;
    std::optional<Character> character;
    character.emplace(fixture.world, desc);
    const auto hit = fixture.world.castRay({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(hit.has_value());
    CHECK((hit->body == character->body()));
    CHECK(hit->userData == 42);
    CHECK(hit->distance == doctest::Approx(2.7f).epsilon(0.02));
    // Not when they do not want to.
    CHECK_FALSE(fixture.world
                    .castRay({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 10.0f,
                             physics::kSolidLayers.without(CollisionLayer::Character))
                    .has_value());

    // A crate that slides against it stops there.
    const BodyId crate = addBox(fixture, Vec3(0.25f), {0.0f, 0.25f, -1.0f}, 5.0f);
    fixture.world.setLinearVelocity(crate, {0.0f, 0.0f, -8.0f});
    walk(fixture, *character, Vec3(0.0f), 60);
    const f32 between = fixture.world.pose(crate).position.z - character->position().z;
    CHECK(between > 0.45f);
    CHECK(between < 1.0f);

    const BodyId body = character->body();
    character.reset();
    CHECK_FALSE(fixture.world.contains(body));
}

TEST_CASE("physics::Character: it does not stumble on the joints of a floor made of plates")
{
    PhysicsFixture fixture;
    // As those of the level: flat meshes, side by side.
    const std::array<Vec3, 4> corners = {Vec3(-0.5f, 0.0f, 0.5f), Vec3(0.5f, 0.0f, 0.5f),
                                         Vec3(0.5f, 0.0f, -0.5f), Vec3(-0.5f, 0.0f, -0.5f)};
    const std::array<u32, 6> indices = {0, 1, 2, 0, 2, 3};
    const std::optional<CollisionShape> plate = CollisionShape::mesh(corners, indices);
    REQUIRE(plate.has_value());
    for (i32 x = -1; x < 12; ++x)
    {
        for (i32 z = -1; z < 12; ++z)
        {
            BodyDesc desc;
            desc.shape = *plate;
            desc.pose.position = {static_cast<f32>(x), 0.0f, static_cast<f32>(z)};
            REQUIRE(fixture.world.createBody(desc).isValid());
        }
    }
    Character character(fixture.world, {});
    const Vec3 velocity(4.0f, 0.0f, 3.0f);
    for (u32 i = 0; i < 120; ++i)
    {
        walk(fixture, character, velocity, 1);
        CAPTURE(i);
        CHECK(isWalkable(character));
        // The edge of the next plate lifts it by a few millimeters.
        CHECK(std::abs(character.position().y) < 0.01f);
        CHECK(glm::dot(character.velocity(), velocity) > 0.95f * glm::dot(velocity, velocity));
    }
}

TEST_CASE("physics::Character: walking allocates nothing")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    addBox(fixture, {2.0f, 0.1f, 2.0f}, {3.0f, 0.1f, 0.0f});
    addBox(fixture, Vec3(0.4f), {4.0f, 0.6f, 0.0f}, 10.0f);
    Character character(fixture.world, {});
    walk(fixture, character, {kWalkSpeed, 0.0f, 0.0f}, 90);
    walk(fixture, character, {-kWalkSpeed, 0.0f, 0.0f}, 90);
    // The steps of the world are another thing: Jolt sorts the bodies that move in new memory.
    tests::AllocationCounter counter(tests::AllocationCounter::Threads::Every);
    u64 allocations = 0;
    for (u32 i = 0; i < 90; ++i)
    {
        const u64 before = fixture.library.allocationCount();
        character.move({kWalkSpeed, -0.1f, 0.0f}, kStep);
        allocations += fixture.library.allocationCount() - before;
        fixture.world.step(kStep);
    }
    counter.stop();
    INFO(counter.report());
    CHECK(counter.count() == 0);
    CHECK(allocations == 0);
}
