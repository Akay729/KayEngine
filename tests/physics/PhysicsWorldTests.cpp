// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <atomic>
#include <initializer_list>
#include <memory>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "PhysicsFixture.h"
#include "ScopedLogLevel.h"

using namespace kay;
using math::Vec3;
using physics::BodyDesc;
using physics::BodyId;
using physics::BodyMotion;
using physics::BodyPose;
using physics::CollisionLayer;
using physics::CollisionShape;
using physics::QueryHit;
using tests::PhysicsFixture;

namespace
{

constexpr f32 kStep = 1.0f / 60.0f;

void checkNear(const Vec3& value, const Vec3& expected, f32 tolerance)
{
    CAPTURE(value.x);
    CAPTURE(value.y);
    CAPTURE(value.z);
    CHECK(glm::distance(value, expected) <= tolerance);
}

// Sixty cubes that fall on a floor and on each other.
std::vector<BodyId> addPile(PhysicsFixture& fixture)
{
    fixture.addFloor();
    std::vector<BodyId> cubes;
    for (u32 index = 0; index < 60; ++index)
    {
        cubes.push_back(fixture.addCube({static_cast<f32>(index % 5) * 1.1f - 2.0f,
                                         1.0f + static_cast<f32>(index / 5) * 1.05f,
                                         static_cast<f32>(index % 3) * 0.3f}));
    }
    fixture.world.optimize();
    return cubes;
}

std::vector<BodyPose> posesOf(const PhysicsFixture& fixture, const std::vector<BodyId>& bodies)
{
    std::vector<BodyPose> poses;
    for (const BodyId body : bodies)
    {
        poses.push_back(fixture.world.pose(body));
    }
    return poses;
}

} // namespace

TEST_CASE("physics::PhysicsWorld: a fast body does not pass through a wall without thickness")
{
    PhysicsFixture fixture;
    const std::vector<Vec3> corners{
        {-2.0f, -2.0f, 0.0f}, {2.0f, -2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {-2.0f, 2.0f, 0.0f}};
    const std::vector<u32> indices{0, 1, 2, 0, 2, 3};
    BodyDesc wall;
    const std::optional<CollisionShape> surface = CollisionShape::mesh(corners, indices);
    REQUIRE(surface.has_value());
    wall.shape = *surface;
    REQUIRE(fixture.world.contains(fixture.world.createBody(wall)));

    // Three meters in a step, towards its outer side.
    BodyDesc ball;
    ball.shape = CollisionShape::sphere(0.1f);
    ball.pose.position = {0.0f, 0.0f, 4.0f};
    ball.motion = BodyMotion::Dynamic;
    ball.layer = CollisionLayer::Dynamic;
    for (const bool fast : {true, false})
    {
        CAPTURE(fast);
        ball.fast = fast;
        const BodyId body = fixture.world.createBody(ball);
        REQUIRE(fixture.world.contains(body));
        fixture.world.setLinearVelocity(body, {0.0f, 0.0f, -180.0f});
        fixture.step(3);
        CHECK((fixture.world.pose(body).position.z > 0.0f) == fast);
        fixture.world.destroyBody(body);
    }
}

TEST_CASE("physics::PhysicsWorld: a ray meets the first body at its distance")
{
    PhysicsFixture fixture;
    const BodyId floor = fixture.addFloor();
    BodyDesc desc;
    desc.shape = CollisionShape::box(Vec3(0.5f));
    desc.pose.position = {0.0f, 0.5f, -3.0f};
    desc.userData = 42;
    const BodyId box = fixture.world.createBody(desc);

    const std::optional<QueryHit> ahead =
        fixture.world.castRay({0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(ahead.has_value());
    CHECK((ahead->body == box));
    CHECK(ahead->userData == 42);
    CHECK(ahead->distance == doctest::Approx(2.5f));
    checkNear(ahead->position, {0.0f, 0.5f, -2.5f}, 1e-4f);
    checkNear(ahead->normal, {0.0f, 0.0f, 1.0f}, 1e-4f);

    const std::optional<QueryHit> down =
        fixture.world.castRay({2.0f, 1.7f, 0.0f}, {0.0f, -1.0f, 0.0f}, 10.0f);
    REQUIRE(down.has_value());
    CHECK((down->body == floor));
    CHECK(down->distance == doctest::Approx(1.7f));
    checkNear(down->normal, {0.0f, 1.0f, 0.0f}, 1e-4f);

    // Too short, and towards nothing.
    CHECK_FALSE(fixture.world.castRay({0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, 2.4f).has_value());
    CHECK_FALSE(fixture.world.castRay({0.0f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, 100.0f).has_value());
    // From inside a solid shape.
    const std::optional<QueryHit> inside =
        fixture.world.castRay({0.0f, 0.5f, -3.0f}, {1.0f, 0.0f, 0.0f}, 10.0f);
    REQUIRE(inside.has_value());
    CHECK(inside->distance == 0.0f);
}

TEST_CASE("physics::PhysicsWorld: both sides of a mesh stop a ray and a sweep")
{
    PhysicsFixture fixture;
    // A wall at z = 0 whose front looks towards +z.
    const std::array<Vec3, 4> corners = {Vec3(-2.0f, -2.0f, 0.0f), Vec3(2.0f, -2.0f, 0.0f),
                                         Vec3(2.0f, 2.0f, 0.0f), Vec3(-2.0f, 2.0f, 0.0f)};
    const std::array<u32, 6> indices = {0, 1, 2, 0, 2, 3};
    BodyDesc desc;
    desc.shape = *CollisionShape::mesh(corners, indices);
    REQUIRE(fixture.world.createBody(desc).isValid());

    for (const f32 side : {1.0f, -1.0f})
    {
        CAPTURE(side);
        const Vec3 start(0.3f, 0.2f, 3.0f * side);
        const Vec3 direction(0.0f, 0.0f, -side);
        const std::optional<QueryHit> ray = fixture.world.castRay(start, direction, 10.0f);
        REQUIRE(ray.has_value());
        CHECK(ray->distance == doctest::Approx(3.0f));
        checkNear(ray->normal, {0.0f, 0.0f, side}, 1e-4f);

        const std::optional<QueryHit> sweep =
            fixture.world.sweep(CollisionShape::sphere(0.25f), {start}, direction, 10.0f);
        REQUIRE(sweep.has_value());
        CHECK(sweep->distance == doctest::Approx(2.75f).epsilon(0.001));
        checkNear(sweep->normal, {0.0f, 0.0f, side}, 1e-3f);
    }
}

TEST_CASE("physics::PhysicsWorld: a sweep stops before the wall")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    BodyDesc desc;
    desc.shape = CollisionShape::box({5.0f, 2.0f, 0.1f});
    desc.pose.position = {0.0f, 2.0f, -4.0f};
    const BodyId wall = fixture.world.createBody(desc);

    // A character, a little above the floor, walks towards it.
    const CollisionShape character = CollisionShape::capsule(0.3f, 0.6f);
    const BodyPose start{Vec3(0.0f, 0.95f, 0.0f)};
    const std::optional<QueryHit> hit = fixture.world.sweep(character, start, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(hit.has_value());
    CHECK((hit->body == wall));
    CHECK(hit->distance == doctest::Approx(3.9f - 0.3f).epsilon(0.001));
    checkNear(hit->normal, {0.0f, 0.0f, 1.0f}, 1e-3f);
    CHECK(hit->position.z == doctest::Approx(-3.9f).epsilon(0.001));

    CHECK_FALSE(fixture.world.sweep(character, start, {0.0f, 0.0f, -1.0f}, 3.5f).has_value());
    // Turned by 90 degrees around x, the capsule lies along z and arrives sooner.
    const BodyPose lying{start.position, glm::angleAxis(math::radians(90.0f), Vec3(1.0f, 0.0f, 0.0f))};
    const std::optional<QueryHit> longer = fixture.world.sweep(character, lying, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(longer.has_value());
    CHECK(longer->distance == doctest::Approx(3.9f - 0.9f).epsilon(0.001));
    // Already in the wall.
    const std::optional<QueryHit> inside =
        fixture.world.sweep(character, {Vec3(0.0f, 1.0f, -4.0f)}, {0.0f, 0.0f, -1.0f}, 10.0f);
    REQUIRE(inside.has_value());
    CHECK(inside->distance == 0.0f);
}

TEST_CASE("physics::PhysicsWorld: an overlap finds each body once")
{
    PhysicsFixture fixture;
    const BodyId floor = fixture.addFloor();
    const BodyId near = fixture.addCube({1.0f, 0.5f, 0.0f});
    const BodyId far = fixture.addCube({5.0f, 0.5f, 0.0f});

    std::vector<BodyId> bodies = {far}; // what was there goes away
    fixture.world.overlap(CollisionShape::sphere(1.0f), {Vec3(0.0f, 0.5f, 0.0f)}, bodies);
    CHECK(bodies.size() == 2);
    CHECK(std::ranges::count(bodies, floor) == 1);
    CHECK(std::ranges::count(bodies, near) == 1);

    fixture.world.overlap(CollisionShape::sphere(1.0f), {Vec3(0.0f, 5.0f, 0.0f)}, bodies);
    CHECK(bodies.empty());
}

TEST_CASE("physics::PhysicsWorld: the layers choose what falls on what and what the queries find")
{
    PhysicsFixture fixture;
    const BodyId floor = fixture.addFloor();
    // Two shelves above the floor that stop nothing: a trigger and a shape for the queries alone.
    BodyDesc shelf;
    shelf.shape = CollisionShape::box({2.0f, 0.1f, 2.0f});
    shelf.pose.position = {0.0f, 2.0f, 0.0f};
    shelf.layer = CollisionLayer::Trigger;
    const BodyId trigger = fixture.world.createBody(shelf);
    shelf.pose.position = {0.0f, 3.0f, 0.0f};
    shelf.layer = CollisionLayer::Query;
    const BodyId query = fixture.world.createBody(shelf);

    const auto below = [&](physics::LayerMask layers) -> BodyId
    {
        const std::optional<QueryHit> hit =
            fixture.world.castRay({0.0f, 9.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 20.0f, layers);
        return hit.has_value() ? hit->body : BodyId{};
    };
    CHECK((below(physics::kSolidLayers) == query));
    CHECK((below(physics::kSolidLayers.without(CollisionLayer::Query)) == floor));
    CHECK((below(CollisionLayer::Trigger) == trigger));
    CHECK((below(CollisionLayer::Static) == floor));
    CHECK_FALSE(below(CollisionLayer::Dynamic).isValid());
    CHECK_FALSE(below({}).isValid());

    const BodyId cube = fixture.addCube({0.0f, 5.0f, 0.0f});
    CHECK((below(CollisionLayer::Dynamic) == cube));
    fixture.step(180);
    CHECK(fixture.world.pose(cube).position.y == doctest::Approx(0.5f).epsilon(0.05));

    // A sweep and an overlap look at the same layers.
    std::vector<BodyId> bodies;
    fixture.world.overlap(CollisionShape::box({0.1f, 9.0f, 0.1f}), {Vec3(1.5f, 0.0f, 0.0f)}, bodies,
                          physics::kAllLayers);
    CHECK(bodies.size() == 3);
    fixture.world.overlap(CollisionShape::box({0.1f, 9.0f, 0.1f}), {Vec3(1.5f, 0.0f, 0.0f)}, bodies,
                          CollisionLayer::Trigger);
    REQUIRE(bodies.size() == 1);
    CHECK((bodies[0] == trigger));
    const std::optional<QueryHit> swept =
        fixture.world.sweep(CollisionShape::sphere(0.2f), {Vec3(1.5f, 9.0f, 0.0f)}, {0.0f, -1.0f, 0.0f},
                            20.0f, CollisionLayer::Trigger);
    REQUIRE(swept.has_value());
    CHECK((swept->body == trigger));
}

TEST_CASE("physics::PhysicsWorld: a cube falls, rests on the floor and falls asleep")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    const BodyId cube = fixture.addCube({0.0f, 3.0f, 0.0f});
    CHECK(fixture.world.isActive(cube));

    fixture.step(1);
    CHECK(fixture.world.linearVelocity(cube).y == doctest::Approx(-9.81f * kStep).epsilon(0.01));
    CHECK(fixture.world.pose(cube).position.y < 3.0f);

    fixture.step(300);
    CHECK_FALSE(fixture.world.isActive(cube));
    CHECK(fixture.world.pose(cube).position.y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(fixture.world.stats().bodyCount == 2);
    CHECK(fixture.world.stats().activeBodyCount == 0);

    // A push wakes it up.
    fixture.world.addImpulse(cube, {3000.0f, 0.0f, 0.0f});
    CHECK(fixture.world.isActive(cube));
    CHECK(fixture.world.linearVelocity(cube).x == doctest::Approx(3.0f).epsilon(0.01));
    fixture.step(30);
    CHECK(fixture.world.pose(cube).position.x > 0.3f);
}

TEST_CASE("physics::PhysicsWorld: a ball that rolls slows down, stops and falls asleep")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    BodyDesc desc;
    desc.shape = CollisionShape::sphere(0.2f);
    desc.motion = BodyMotion::Dynamic;
    desc.layer = CollisionLayer::Dynamic;
    desc.mass = 2.0f;
    desc.pose.position = {0.0f, 0.2f, 0.0f};
    const BodyId ball = fixture.world.createBody(desc);
    fixture.world.addImpulse(ball, {0.3f, 0.0f, 0.0f});
    fixture.step(5 * 60);
    CHECK(fixture.world.isActive(ball));
    const f32 speed = fixture.world.linearVelocity(ball).x;
    CHECK(speed > 0.06f);
    fixture.step(5 * 60);
    CHECK(fixture.world.linearVelocity(ball).x < speed);
    fixture.step(20 * 60);
    CHECK_FALSE(fixture.world.isActive(ball));
    CHECK(fixture.world.pose(ball).position.y == doctest::Approx(0.2f).epsilon(0.001));
}

TEST_CASE("physics::PhysicsWorld: a kinematic body arrives where it is told and pushes what it meets")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    const BodyId cube = fixture.addCube({2.0f, 0.5f, 0.0f});
    BodyDesc desc;
    desc.shape = CollisionShape::box({0.1f, 0.5f, 1.0f});
    desc.pose.position = {0.0f, 0.6f, 0.0f};
    desc.motion = BodyMotion::Kinematic;
    desc.layer = CollisionLayer::Dynamic;
    const BodyId door = fixture.world.createBody(desc);

    BodyPose target = desc.pose;
    for (u32 index = 0; index < 120; ++index)
    {
        target.position.x += 0.02f;
        target.rotation = glm::angleAxis(static_cast<f32>(index) * 0.001f, Vec3(0.0f, 1.0f, 0.0f));
        fixture.world.moveKinematic(door, target, kStep);
        fixture.step(1);
        checkNear(fixture.world.pose(door).position, target.position, 1e-4f);
        CHECK(std::abs(glm::dot(fixture.world.pose(door).rotation, target.rotation)) > 0.99999f);
    }
    CHECK(fixture.world.pose(cube).position.x > 2.8f);
    // The same place again: it stops.
    fixture.world.moveKinematic(door, target, kStep);
    fixture.step(5);
    checkNear(fixture.world.pose(door).position, target.position, 1e-4f);

    fixture.world.setPose(cube, {Vec3(-3.0f, 0.5f, 2.0f)});
    checkNear(fixture.world.pose(cube).position, {-3.0f, 0.5f, 2.0f}, 1e-5f);
}

TEST_CASE("physics::PhysicsWorld: the threads do not change what happens")
{
    const auto run = [](u32 threadCount)
    {
        PhysicsFixture fixture(threadCount);
        const std::vector<BodyId> cubes = addPile(fixture);
        fixture.step(120);
        return posesOf(fixture, cubes);
    };
    const std::vector<BodyPose> alone = run(1);
    const std::vector<BodyPose> together = run(4);
    CHECK((alone == together));
    // They did move, and none went through the floor.
    CHECK(std::ranges::all_of(alone, [](const BodyPose& pose) { return pose.position.y > 0.3f; }));
}

// JobSystem::submit runs a job at once when the queue of the thread has no place for it, and Jolt stops the
// program if one of its jobs runs inside another. It also happens, rarely, when the queue is not full.
TEST_CASE("physics::PhysicsWorld: a step from a thread whose queue fills up")
{
    constexpr u32 kSteps = 80;
    std::vector<BodyPose> expected;
    {
        PhysicsFixture fixture(1);
        const std::vector<BodyId> cubes = addPile(fixture);
        fixture.step(kSteps);
        expected = posesOf(fixture, cubes);
    }
    PhysicsFixture fixture(4);
    const std::vector<BodyId> cubes = addPile(fixture);

    // The other threads are kept busy, so only this one empties its queue.
    std::atomic<u32> held = 0;
    std::atomic<bool> open = false;
    std::vector<std::unique_ptr<Job>> holds;
    while (held.load() + 1 < fixture.jobs.threadCount())
    {
        const u32 before = held.load();
        holds.push_back(std::make_unique<Job>(
            [&held, &open](u32, u32, u32 thread)
            {
                if (thread == 0)
                {
                    return; // here it would wait for itself
                }
                ++held;
                open.wait(false);
            }));
        fixture.jobs.submit(*holds.back());
        while (held.load() == before && !holds.back()->isDone())
        {
            std::this_thread::yield();
        }
    }

    // How many jobs the queue holds: the first that does not fit runs at once.
    std::vector<std::unique_ptr<Job>> fillers;
    do
    {
        fillers.push_back(std::make_unique<Job>([](u32, u32, u32) {}));
        fixture.jobs.submit(*fillers.back());
    } while (!fillers.back()->isDone());
    fillers.pop_back();
    const auto drain = [&fixture, &fillers]
    {
        for (const std::unique_ptr<Job>& filler : fillers)
        {
            fixture.jobs.wait(*filler);
        }
    };
    drain();
    CHECK(fillers.size() > kSteps);

    // Each step finds a place more than the one before, so the queue fills up at each point of a step.
    for (u32 places = 0; places < kSteps; ++places)
    {
        for (usize index = places; index < fillers.size(); ++index)
        {
            fixture.jobs.submit(*fillers[index]);
        }
        fixture.step(1);
        drain();
    }
    open = true;
    open.notify_all();
    for (const std::unique_ptr<Job>& hold : holds)
    {
        fixture.jobs.wait(*hold);
    }
    CHECK((posesOf(fixture, cubes) == expected));
}

TEST_CASE("physics::PhysicsWorld: a step takes no memory once the world runs")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    for (u32 index = 0; index < 40; ++index)
    {
        fixture.addCube(
            {static_cast<f32>(index % 5) * 1.1f - 2.0f, 1.0f + static_cast<f32>(index / 5) * 1.1f, 0.0f});
    }
    fixture.world.optimize();
    fixture.step(120);
    const u64 before = fixture.library.allocationCount();
    const u64 bytes = fixture.library.memoryBytes();
    tests::AllocationCounter counter(tests::AllocationCounter::Threads::Every);
    fixture.step(60);
    const std::optional<QueryHit> hit =
        fixture.world.castRay({0.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 50.0f);
    counter.stop();
    CHECK(hit.has_value());
    INFO(counter.report());
    CHECK(counter.count() == 0);
    CHECK(fixture.library.allocationCount() == before);
    CHECK(fixture.library.memoryBytes() == bytes);
    CHECK(bytes > 0);
}

TEST_CASE("physics::PhysicsWorld: bodies destroyed are gone and give their memory back")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    const BodyId cube = fixture.addCube({0.0f, 1.0f, 0.0f});
    CHECK(fixture.world.contains(cube));
    CHECK_FALSE(fixture.world.contains({}));
    fixture.step(1);
    fixture.world.destroyBody(cube);
    CHECK_FALSE(fixture.world.contains(cube));
    CHECK(fixture.world.stats().bodyCount == 1);
    // The next body takes its place, not its name.
    const BodyId next = fixture.addCube({0.0f, 1.0f, 0.0f});
    CHECK((next != cube));
    CHECK_FALSE(fixture.world.contains(cube));

    const u64 bytes = fixture.library.memoryBytes();
    {
        physics::PhysicsWorld other(fixture.jobs);
        CHECK(fixture.library.memoryBytes() > bytes);
    }
    CHECK(fixture.library.memoryBytes() == bytes);
}

TEST_CASE("physics::PhysicsWorld: what it refuses")
{
    physics::PhysicsWorldDesc small;
    small.maxBodies = 2;
    PhysicsFixture fixture(1, small);
    const tests::ExpectedErrors expected;

    const std::array<Vec3, 3> corners = {Vec3(0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f)};
    const std::array<u32, 3> indices = {0, 1, 2};
    BodyDesc desc;
    desc.shape = *CollisionShape::mesh(corners, indices);
    desc.motion = BodyMotion::Dynamic;
    desc.layer = CollisionLayer::Dynamic;
    CHECK_FALSE(fixture.world.createBody(desc).isValid());

    CHECK(fixture.addFloor().isValid());
    CHECK(fixture.addCube({0.0f, 1.0f, 0.0f}).isValid());
    CHECK_FALSE(fixture.addCube({0.0f, 3.0f, 0.0f}).isValid());
}

TEST_CASE("physics::PhysicsWorld: the triangles for the debug drawing are near the box")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    fixture.addCube({3.0f, 0.5f, 0.0f});
    std::vector<physics::CollisionTriangle> triangles;
    fixture.world.collectTriangles({Vec3(2.0f, 0.2f, -1.0f), Vec3(4.0f, 2.0f, 1.0f)}, 1000, triangles);
    CHECK(triangles.size() == 12);
    CHECK((triangles[0].motion == BodyMotion::Dynamic));
    CHECK(triangles[0].active);
    for (const physics::CollisionTriangle& triangle : triangles)
    {
        for (const Vec3& corner : triangle.corners)
        {
            checkNear(corner, {3.0f, 0.5f, 0.0f}, 0.87f);
        }
    }

    // Up to the number asked, those that were there included.
    fixture.world.collectTriangles({Vec3(-20.0f), Vec3(20.0f)}, 15, triangles);
    CHECK(triangles.size() == 15);
    triangles.clear();
    fixture.world.collectTriangles({Vec3(-20.0f), Vec3(20.0f)}, 1000, triangles, CollisionLayer::Static);
    CHECK(triangles.size() == 12);
    CHECK((triangles[0].motion == BodyMotion::Static));
}

TEST_CASE("physics::PhysicsWorld: it tells the hits once, with how hard they were")
{
    PhysicsFixture fixture;
    const BodyId floor = fixture.addFloor();
    const physics::SurfaceId wood = physics::surfaceId("wood");
    BodyDesc desc;
    desc.shape = CollisionShape::box(Vec3(0.25f), Vec3(0.0f), wood);
    desc.motion = BodyMotion::Dynamic;
    desc.layer = CollisionLayer::Dynamic;
    desc.pose.position = {1.0f, 1.25f, 0.0f}; // a meter to fall: 4.4 m/s
    desc.mass = 10.0f;
    desc.userData = 5;
    const BodyId crate = fixture.world.createBody(desc);

    std::vector<physics::Impact> impacts;
    for (u32 i = 0; i < 120; ++i)
    {
        fixture.step(1);
        impacts.insert(impacts.end(), fixture.world.impacts().begin(), fixture.world.impacts().end());
    }
    REQUIRE(impacts.size() == 1);
    const physics::Impact& impact = impacts.front();
    const usize first = impact.bodies[0] == crate ? 0u : 1u;
    CHECK((impact.bodies[first] == crate));
    CHECK((impact.bodies[1 - first] == floor));
    CHECK(impact.userData[first] == 5);
    CHECK(impact.speed == doctest::Approx(4.4f).epsilon(0.05));
    CHECK(impact.impulse == doctest::Approx(44.0f).epsilon(0.1));
    checkNear(impact.position, {1.0f, 0.0f, 0.0f}, 0.05f);
    checkNear(impact.normal, {0.0f, first == 0 ? -1.0f : 1.0f, 0.0f}, 0.01f);
    CHECK((impact.surfaces[first] == wood));
    CHECK((impact.surfaces[1 - first] == physics::SurfaceId::None));
}

TEST_CASE("physics::PhysicsWorld: a hit that is too weak is not told")
{
    physics::PhysicsWorldDesc worldDesc;
    worldDesc.minImpactImpulse = 60.0f;
    PhysicsFixture fixture(0, worldDesc);
    fixture.addFloor();
    BodyDesc desc;
    desc.shape = CollisionShape::box(Vec3(0.25f));
    desc.motion = BodyMotion::Dynamic;
    desc.layer = CollisionLayer::Dynamic;
    for (const f32 mass : {10.0f, 20.0f})
    {
        CAPTURE(mass);
        desc.pose.position = {mass / 10.0f, 1.25f, 0.0f};
        desc.mass = mass;
        const BodyId crate = fixture.world.createBody(desc);
        usize count = 0;
        for (u32 i = 0; i < 60; ++i)
        {
            fixture.step(1);
            count += fixture.world.impacts().size();
        }
        CHECK(count == (mass > 15.0f ? 1u : 0u));
        fixture.world.destroyBody(crate);
    }
}

TEST_CASE("physics::PhysicsWorld: a body that starts asleep waits to be touched")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    BodyDesc desc;
    desc.shape = CollisionShape::box(Vec3(0.25f));
    desc.motion = BodyMotion::Dynamic;
    desc.layer = CollisionLayer::Dynamic;
    desc.asleep = true;
    desc.pose.position = {0.0f, 1.0f, 0.0f}; // in the air, where nothing holds it
    const BodyId body = fixture.world.createBody(desc);
    fixture.step(60);
    CHECK(fixture.world.stats().activeBodyCount == 0u);
    checkNear(fixture.world.pose(body).position, {0.0f, 1.0f, 0.0f}, 0.0f);

    desc.asleep = false;
    desc.pose.position = {0.1f, 2.0f, 0.0f};
    REQUIRE(fixture.world.createBody(desc).isValid());
    fixture.step(120);
    CHECK(fixture.world.pose(body).position.y < 0.5f);
}

TEST_CASE("physics::PhysicsWorld: a body passes from the physics to the game, and back")
{
    PhysicsFixture fixture;
    fixture.addFloor();
    const BodyId body = fixture.addCube({0.0f, 4.0f, 0.0f});
    fixture.step(20);
    const Vec3 taken = fixture.world.pose(body).position;
    CHECK(taken.y < 4.0f);
    fixture.world.setMotion(body, BodyMotion::Kinematic);
    fixture.step(60);
    checkNear(fixture.world.pose(body).position, taken, 0.0f); // in the air, and still
    fixture.world.moveKinematic(body, {{1.0f, 3.0f, 0.0f}}, 1.0f / 60.0f);
    fixture.step(1);
    checkNear(fixture.world.pose(body).position, {1.0f, 3.0f, 0.0f}, 1e-4f);
    fixture.world.moveKinematic(body, {{1.0f, 3.0f, 0.0f}}, 1.0f / 60.0f);
    fixture.step(1);
    fixture.world.setMotion(body, BodyMotion::Dynamic);
    fixture.step(180);
    checkNear(fixture.world.pose(body).position, {1.0f, 0.5f, 0.0f}, 0.03f);
}
