// SPDX-License-Identifier: MIT
#include <array>
#include <cmath>
#include <initializer_list>
#include <vector>

#include <doctest/doctest.h>

#include "PhysicsFixture.h"
#include "ScopedLogLevel.h"

using namespace kay;
using math::Vec3;
using physics::CollisionShape;
using tests::PhysicsFixture;

namespace
{

// The corners of a box, in the order of the bits x, y, z.
std::vector<Vec3> boxCorners(const Vec3& min, const Vec3& max)
{
    std::vector<Vec3> corners;
    for (u32 index = 0; index < 8; ++index)
    {
        corners.emplace_back((index & 1u) != 0 ? max.x : min.x, (index & 2u) != 0 ? max.y : min.y,
                             (index & 4u) != 0 ? max.z : min.z);
    }
    return corners;
}

// A hilly square of 8 by 8 meters around the origin, seen from above.
struct Hills
{
    std::vector<Vec3> positions;
    std::vector<u32> indices;
};
Hills hills()
{
    constexpr u32 kSide = 33;
    Hills hills;
    for (u32 z = 0; z < kSide; ++z)
    {
        for (u32 x = 0; x < kSide; ++x)
        {
            const f32 px = static_cast<f32>(x) * 0.25f - 4.0f;
            const f32 pz = static_cast<f32>(z) * 0.25f - 4.0f;
            hills.positions.emplace_back(px, 0.5f * std::sin(px * 1.7f) * std::cos(pz * 1.3f), pz);
        }
    }
    for (u32 z = 0; z + 1 < kSide; ++z)
    {
        for (u32 x = 0; x + 1 < kSide; ++x)
        {
            const u32 corner = z * kSide + x;
            for (const u32 index :
                 {corner, corner + kSide, corner + 1, corner + 1, corner + kSide, corner + kSide + 1})
            {
                hills.indices.push_back(index);
            }
        }
    }
    return hills;
}

void checkNear(const Vec3& value, const Vec3& expected, f32 tolerance)
{
    CAPTURE(value.x);
    CAPTURE(value.y);
    CAPTURE(value.z);
    CHECK(glm::distance(value, expected) <= tolerance);
}

} // namespace

TEST_CASE("physics::CollisionShape: size, volume and what can move")
{
    const physics::PhysicsLibrary library;

    const CollisionShape box = CollisionShape::box({1.0f, 2.0f, 3.0f}, {10.0f, 0.0f, 0.0f});
    CHECK(box.isValid());
    CHECK(box.canMove());
    checkNear(box.bounds().min, {9.0f, -2.0f, -3.0f}, 1e-4f);
    checkNear(box.bounds().max, {11.0f, 2.0f, 3.0f}, 1e-4f);
    CHECK(box.volume() == doctest::Approx(48.0f));

    // A sheet of paper is not flat: it would have no inside.
    const CollisionShape sheet = CollisionShape::box({0.1f, 0.0f, 0.15f});
    CHECK(sheet.bounds().size().y == doctest::Approx(2.0f * CollisionShape::kMinHalfExtent));

    const CollisionShape capsule = CollisionShape::capsule(0.3f, 0.6f);
    checkNear(capsule.bounds().max, {0.3f, 0.9f, 0.3f}, 1e-4f);
    CHECK(CollisionShape::sphere(0.5f).volume() == doctest::Approx(4.0f / 3.0f * math::kPi * 0.125f));

    const std::optional<CollisionShape> hull =
        CollisionShape::convexHull(boxCorners({0.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 1.0f}));
    REQUIRE(hull.has_value());
    CHECK(hull->canMove());
    CHECK(hull->volume() == doctest::Approx(2.0f).epsilon(0.02));
    // Its center of mass is not at the origin, but its box is where the points are.
    checkNear(hull->bounds().min, {0.0f, 0.0f, 0.0f}, 0.01f);
    checkNear(hull->bounds().max, {2.0f, 1.0f, 1.0f}, 0.01f);

    const Hills surface = hills();
    const std::optional<CollisionShape> mesh = CollisionShape::mesh(surface.positions, surface.indices);
    REQUIRE(mesh.has_value());
    CHECK_FALSE(mesh->canMove());
    CHECK(mesh->triangleCount() == surface.indices.size() / 3);
    CHECK(mesh->volume() == 0.0f);
    CHECK(mesh->memoryBytes() > 0);

    const CollisionShape none;
    CHECK_FALSE(none.isValid());
    CHECK_FALSE(none.canMove());
    CHECK(none.bounds().isEmpty());
}

TEST_CASE("physics::CollisionShape: scaled shares the data and mirrors")
{
    const physics::PhysicsLibrary library;
    const std::optional<CollisionShape> hull =
        CollisionShape::convexHull(boxCorners({0.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 1.0f}));
    REQUIRE(hull.has_value());
    const std::optional<CollisionShape> mirrored = hull->scaled({-1.0f, 3.0f, 0.5f});
    REQUIRE(mirrored.has_value());
    checkNear(mirrored->bounds().min, {-2.0f, 0.0f, 0.0f}, 0.03f);
    checkNear(mirrored->bounds().max, {0.0f, 3.0f, 0.5f}, 0.03f);

    const tests::ExpectedErrors expected;
    CHECK_FALSE(hull->scaled({1.0f, 0.0f, 1.0f}).has_value());
    CHECK_FALSE(CollisionShape::sphere(1.0f).scaled({1.0f, 2.0f, 1.0f}).has_value());
    CHECK(CollisionShape::sphere(1.0f).scaled(Vec3(2.0f)).has_value());
}

TEST_CASE("physics::CollisionShape: points and triangles that make no shape")
{
    const physics::PhysicsLibrary library;
    const tests::ExpectedErrors expected;
    const std::array<Vec3, 3> line = {Vec3(0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(2.0f, 0.0f, 0.0f)};
    CHECK_FALSE(CollisionShape::convexHull(line).has_value());
    CHECK_FALSE(CollisionShape::convexHull({}).has_value());
    const std::array<u32, 3> indices = {0, 1, 2};
    CHECK_FALSE(CollisionShape::mesh(line, indices).has_value());
    CHECK_FALSE(CollisionShape::mesh({}, {}).has_value());
}

TEST_CASE("physics::CollisionShape: a shape read back answers the rays as the one that was made")
{
    PhysicsFixture fixture;
    const Hills surface = hills();
    std::vector<CollisionShape> made;
    made.push_back(*CollisionShape::mesh(surface.positions, surface.indices));
    made.push_back(*CollisionShape::convexHull(surface.positions));
    made.push_back(CollisionShape::box({1.0f, 0.5f, 2.0f}, {0.5f, 0.0f, 0.0f}));
    made.push_back(*made[0].scaled({1.5f, 2.0f, -1.0f}));

    for (const CollisionShape& shape : made)
    {
        CAPTURE(shape.triangleCount());
        std::vector<std::byte> bytes;
        shape.save(bytes);
        const std::optional<CollisionShape> read = CollisionShape::load(bytes);
        REQUIRE(read.has_value());
        CHECK(read->triangleCount() == shape.triangleCount());
        CHECK((read->bounds() == shape.bounds()));

        physics::BodyDesc desc;
        desc.shape = shape;
        const physics::BodyId first = fixture.world.createBody(desc);
        // The same place in another world: two bodies in one would hide each other.
        physics::PhysicsWorld other(fixture.jobs);
        desc.shape = *read;
        REQUIRE(other.createBody(desc).isValid());

        u32 hits = 0;
        for (u32 index = 0; index < 400; ++index)
        {
            const Vec3 origin(static_cast<f32>(index % 20) * 0.41f - 3.9f, 5.0f,
                              static_cast<f32>(index / 20) * 0.41f - 3.9f);
            const Vec3 direction =
                glm::normalize(Vec3(std::sin(static_cast<f32>(index)) * 0.4f, -1.0f, 0.1f));
            const std::optional<physics::QueryHit> a = fixture.world.castRay(origin, direction, 20.0f);
            const std::optional<physics::QueryHit> b = other.castRay(origin, direction, 20.0f);
            REQUIRE(a.has_value() == b.has_value());
            if (a.has_value())
            {
                ++hits;
                CHECK(a->distance == b->distance);
                CHECK((a->normal == b->normal));
            }
        }
        CHECK(hits > 50);
        fixture.world.destroyBody(first);
    }
}

TEST_CASE("physics::CollisionShape: bytes cut short are refused")
{
    const physics::PhysicsLibrary library;
    std::vector<std::byte> bytes;
    CollisionShape::box(Vec3(1.0f)).save(bytes);
    REQUIRE(CollisionShape::load(bytes).has_value());

    const tests::ExpectedErrors expected;
    for (const usize size : {usize{0}, usize{3}, usize{5}, bytes.size() / 2, bytes.size() - 1})
    {
        CAPTURE(size);
        CHECK_FALSE(CollisionShape::load(std::span(bytes).first(size)).has_value());
    }
}

TEST_CASE("physics::CollisionShape: who touches it learns what it is made of")
{
    const physics::SurfaceId wood = physics::surfaceId("wood");
    const physics::SurfaceId stone = physics::surfaceId("stone");
    CHECK((wood != stone));
    CHECK((wood == physics::surfaceId("wood")));
    CHECK((physics::surfaceId("") == physics::SurfaceId::None));

    // Two triangles of wood and two of stone, side by side, and a box of stone above a third place.
    const std::vector<Vec3> positions{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f},
                                      {1.0f, 0.0f, 1.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 1.0f}};
    const std::vector<u32> indices{0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5};
    const std::vector<physics::SurfaceId> surfaces{wood, wood, stone, stone};
    PhysicsFixture fixture;
    const std::optional<CollisionShape> floor = CollisionShape::mesh(positions, indices, surfaces);
    REQUIRE(floor.has_value());
    std::vector<std::byte> bytes;
    floor->save(bytes);
    const std::optional<CollisionShape> read = CollisionShape::load(bytes);
    REQUIRE(read.has_value());
    const std::optional<CollisionShape> larger = read->scaled({2.0f, 1.0f, 2.0f});
    REQUIRE(larger.has_value());
    physics::BodyDesc desc;
    desc.shape = *larger;
    REQUIRE(fixture.world.createBody(desc).isValid());
    desc.shape = CollisionShape::box(Vec3(0.5f), {0.0f, 1.0f, 0.0f}, stone); // inside a shape that moves it
    desc.pose.position = {8.0f, 0.0f, 1.0f};
    REQUIRE(fixture.world.createBody(desc).isValid());
    desc.shape = CollisionShape::sphere(0.5f);
    desc.pose.position = {10.0f, 0.0f, 1.0f};
    REQUIRE(fixture.world.createBody(desc).isValid());

    for (const auto& [x, surface] :
         {std::pair{0.5f, wood}, std::pair{1.8f, wood}, std::pair{2.2f, stone}, std::pair{3.5f, stone},
          std::pair{8.0f, stone}, std::pair{10.0f, physics::SurfaceId::None}})
    {
        CAPTURE(x);
        const Vec3 above(x, 5.0f, 1.0f);
        const auto hit = fixture.world.castRay(above, {0.0f, -1.0f, 0.0f}, 10.0f);
        REQUIRE(hit.has_value());
        CHECK((hit->surface == surface));
        const auto swept =
            fixture.world.sweep(CollisionShape::sphere(0.05f), {above}, {0.0f, -1.0f, 0.0f}, 10.0f);
        REQUIRE(swept.has_value());
        CHECK((swept->surface == surface));
    }
}
