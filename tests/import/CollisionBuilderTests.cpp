// SPDX-License-Identifier: MIT
// The shapes that import::buildCollision makes of a mesh, for the bodies of kay::physics.
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/import/CollisionBuilder.h"
#include "kay/import/CookedWriter.h"
#include "kay/math/Math.h"
#include "physics/PhysicsFixture.h"

using namespace kay;
using assets::SceneMesh;
using import::buildCollision;
using math::Vec3;
using physics::BodyDesc;
using physics::CollisionShape;
using physics::MeshShapes;
using physics::PhysicsLibrary;
using physics::QueryHit;
using tests::PhysicsFixture;

namespace
{

// A mesh of one part.
[[nodiscard]] SceneMesh meshOf(const std::vector<Vec3>& positions, std::vector<u32> indices)
{
    SceneMesh mesh;
    for (const Vec3& position : positions)
    {
        mesh.vertices.emplace_back().position = {position.x, position.y, position.z};
    }
    mesh.indices = std::move(indices);
    mesh.parts.emplace_back().indexCount = static_cast<u32>(mesh.indices.size());
    assets::computeBounds(mesh);
    return mesh;
}

// A floor of `size` by `size` meters, seen from above, in cells of 1/8 of it, with 16 tips that are `bump`
// meters high.
[[nodiscard]] SceneMesh floorMesh(f32 size, f32 bump)
{
    constexpr u32 kSide = 9;
    std::vector<Vec3> positions;
    std::vector<u32> indices;
    for (u32 z = 0; z < kSide; ++z)
    {
        for (u32 x = 0; x < kSide; ++x)
        {
            const Vec3 place(static_cast<f32>(x), x % 2 == 1 && z % 2 == 1 ? bump : 0.0f,
                             static_cast<f32>(z));
            positions.push_back(place * Vec3(size / 8.0f, 1.0f, size / 8.0f));
            if (x + 1 < kSide && z + 1 < kSide)
            {
                const u32 corner = z * kSide + x;
                indices.insert(indices.end(), {corner, corner + kSide, corner + 1, corner + 1, corner + kSide,
                                               corner + kSide + 1});
            }
        }
    }
    return meshOf(positions, std::move(indices));
}

[[nodiscard]] SceneMesh sphereMesh(f32 radius)
{
    const assets::Mesh sphere = assets::makeSphere(radius, 96, 48);
    SceneMesh mesh;
    mesh.vertices = sphere.vertices;
    mesh.indices.assign(sphere.indices.begin(), sphere.indices.end());
    mesh.parts.emplace_back().indexCount = static_cast<u32>(mesh.indices.size());
    assets::computeBounds(mesh);
    return mesh;
}

} // namespace

TEST_CASE("import::buildCollision: a flat floor becomes two triangles, and a thin slab when it moves")
{
    const PhysicsLibrary library;
    const MeshShapes shapes = buildCollision(floorMesh(4.0f, 0.0f));
    REQUIRE(shapes.surface.isValid());
    CHECK(shapes.surface.triangleCount() == 2);
    CHECK_FALSE(shapes.surface.canMove());
    CHECK(shapes.surface.bounds().max.x == doctest::Approx(4.0f));

    REQUIRE(shapes.solid.isValid());
    CHECK(shapes.solid.canMove());
    CHECK(shapes.solid.bounds().size().y == doctest::Approx(2.0f * CollisionShape::kMinHalfExtent));
    CHECK(shapes.solid.volume() == doctest::Approx(4.0f * 4.0f * 2.0f * CollisionShape::kMinHalfExtent));
}

TEST_CASE("import::buildCollision: the surface stays near the mesh, as the scene places it")
{
    const PhysicsLibrary library;
    const u32 all = 8 * 8 * 2;
    CHECK(buildCollision(floorMesh(4.0f, 0.002f)).surface.triangleCount() < all / 4);
    CHECK(buildCollision(floorMesh(4.0f, 0.1f)).surface.triangleCount() == all);
    // Drawn in centimeters, with a node that makes it a hundred times smaller, it is the same floor.
    SceneMesh inCentimeters = floorMesh(400.0f, 0.4f);
    CHECK(buildCollision(inCentimeters).surface.triangleCount() > all * 3 / 4);
    CHECK(buildCollision(inCentimeters, 0.01f).surface.triangleCount() < all / 4);
    CHECK(buildCollision(floorMesh(400.0f, 0.0f), 0.01f).solid.bounds().size().y ==
          doctest::Approx(200.0f * CollisionShape::kMinHalfExtent));
}

TEST_CASE("import::buildCollision: a wall keeps the sides of its doorways")
{
    // Three pieces of a wall of the test room. The side of the first, beside a door, is split by two
    // triangles without an area, which made the simplification take that piece away.
    const std::vector<Vec3> positions = {
        {0.0f, 0.0f, 3.9f}, {0.0f, 0.4f, 3.9f}, {0.0f, 0.5f, 3.9f}, {0.0f, 2.0f, 3.9f}, {0.0f, 0.0f, 4.5f},
        {0.0f, 0.0f, 0.0f}, {0.0f, 0.4f, 0.0f}, {0.0f, 0.0f, 0.9f}, {0.0f, 0.4f, 0.9f}, {0.0f, 0.4f, 2.7f}};
    const std::vector<u32> indices = {1, 2, 3, 0, 1, 3, 4, 0, 3, 6, 7, 5, 9, 7, 8};
    PhysicsFixture fixture;
    BodyDesc desc;
    desc.shape = buildCollision(meshOf(positions, indices)).surface;
    REQUIRE(desc.shape.isValid());
    CHECK(desc.shape.triangleCount() == 3);
    REQUIRE(fixture.world.contains(fixture.world.createBody(desc)));
    for (const auto& [y, z] : {std::pair{0.01f, 3.91f},
                               {0.01f, 4.48f},
                               {1.0f, 3.91f},
                               {1.95f, 3.905f},
                               {0.01f, 0.01f},
                               {0.39f, 0.91f}})
    {
        CAPTURE(y);
        CAPTURE(z);
        CHECK(fixture.world.castRay(Vec3(1.0f, y, z), Vec3(-1.0f, 0.0f, 0.0f), 2.0f).has_value());
    }
}

TEST_CASE("import::buildCollision: what moves is a box, or a convex hull")
{
    const PhysicsLibrary library;
    // A box, whatever its place in the mesh.
    const assets::Mesh cube = assets::makeCube(1.0f);
    SceneMesh box;
    box.vertices = cube.vertices;
    for (assets::MeshVertex& vertex : box.vertices)
    {
        vertex.position = {vertex.position[0] * 2.0f + 5.0f, vertex.position[1], vertex.position[2]};
    }
    box.indices.assign(cube.indices.begin(), cube.indices.end());
    box.parts.emplace_back().indexCount = static_cast<u32>(box.indices.size());
    const MeshShapes boxShapes = buildCollision(box);
    CHECK(boxShapes.surface.triangleCount() == 12);
    CHECK(boxShapes.solid.volume() == doctest::Approx(2.0f));
    CHECK(boxShapes.solid.bounds().center().x == doctest::Approx(5.0f));

    // A ball: far fewer triangles than those that are drawn, and nearly its volume.
    const SceneMesh ball = sphereMesh(0.5f);
    const MeshShapes ballShapes = buildCollision(ball);
    CHECK(ballShapes.surface.triangleCount() * 10 < ball.indices.size() / 3);
    const f32 volume = 4.0f / 3.0f * math::kPi * 0.125f;
    CHECK(ballShapes.solid.volume() > 0.85f * volume);
    CHECK(ballShapes.solid.volume() <= 1.001f * volume);

    // Two boxes side by side are one hull.
    SceneMesh pair = box;
    for (const assets::MeshVertex& vertex : box.vertices)
    {
        pair.vertices.push_back(vertex);
        pair.vertices.back().position[1] += 3.0f;
    }
    pair.parts.push_back(pair.parts[0]);
    pair.parts[1].firstIndex = pair.parts[0].indexCount;
    for (const u32 index : box.indices)
    {
        pair.indices.push_back(index + static_cast<u32>(box.vertices.size()));
    }
    const MeshShapes pairShapes = buildCollision(pair);
    CHECK(pairShapes.surface.triangleCount() == 24);
    CHECK(pairShapes.solid.volume() == doctest::Approx(8.0f));
}

TEST_CASE("import::buildCollision: a mesh without a surface has no shapes")
{
    const PhysicsLibrary library;
    const std::vector<Vec3> line = {Vec3(0.0f), Vec3(1.0f), Vec3(2.0f)};
    for (const SceneMesh& mesh : {SceneMesh{}, meshOf({}, {}), meshOf(line, {0, 1, 2})})
    {
        const MeshShapes shapes = buildCollision(mesh);
        CHECK_FALSE(shapes.surface.isValid());
        CHECK_FALSE(shapes.solid.isValid());
        const assets::CookedCollision cooked = import::saveCollision(shapes);
        CHECK(cooked.surface.empty());
        CHECK(cooked.solid.empty());
    }
}

TEST_CASE("import::buildCollision: the triangles made by hand take the place of the mesh")
{
    const PhysicsLibrary library;
    SceneMesh ball = sphereMesh(0.5f);
    ball.collision.positions = {
        {-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {0.0f, -1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}};
    ball.collision.indices = {0, 1, 2, 0, 3, 1, 1, 3, 2, 2, 3, 0};
    const MeshShapes shapes = buildCollision(ball);
    CHECK(shapes.surface.triangleCount() == 4);
    CHECK(shapes.solid.triangleCount() == 4);
    CHECK(shapes.solid.bounds().min.y == doctest::Approx(-1.0f));
}

TEST_CASE("import::buildCollision: the line between two materials stays, and a solid is of the larger one")
{
    // A floor whose first 2 rows of 8 are of stone, and the others of wood.
    SceneMesh mesh = floorMesh(8.0f, 0.0f);
    const u32 all = mesh.parts[0].indexCount;
    mesh.parts[0].indexCount = all / 4;
    mesh.parts[0].material = 1;
    mesh.parts.push_back(mesh.parts[0]);
    mesh.parts[1].firstIndex = all / 4;
    mesh.parts[1].indexCount = all - all / 4;
    mesh.parts[1].material = 0;
    std::vector<assets::Material> materials(2);
    materials[0].surface = "wood";
    materials[1].surface = "stone";
    const std::vector<physics::SurfaceId> surfaces = import::partSurfaces(mesh, materials);
    REQUIRE(surfaces.size() == 2);
    const physics::SurfaceId stone = physics::surfaceId("stone");
    const physics::SurfaceId wood = physics::surfaceId("wood");
    CHECK((surfaces[0] == stone));
    CHECK((surfaces[1] == wood));

    PhysicsFixture fixture;
    const MeshShapes shapes = buildCollision(mesh, 1.0f, surfaces);
    CHECK(shapes.surface.triangleCount() == 4);
    CHECK(buildCollision(mesh).surface.triangleCount() == 2); // nobody has said what it is made of
    BodyDesc desc;
    desc.shape = shapes.surface;
    REQUIRE(fixture.world.createBody(desc).isValid());
    desc.shape = shapes.solid;
    desc.pose.position = {20.0f, 0.0f, 0.0f};
    REQUIRE(fixture.world.createBody(desc).isValid());
    for (const auto& [place, surface] :
         {std::pair{Vec3(1.0f, 1.0f, 0.5f), stone}, std::pair{Vec3(7.0f, 1.0f, 1.9f), stone},
          std::pair{Vec3(1.0f, 1.0f, 2.1f), wood}, std::pair{Vec3(7.0f, 1.0f, 7.0f), wood},
          std::pair{Vec3(21.0f, 1.0f, 0.5f), wood}})
    {
        CAPTURE(place.x);
        CAPTURE(place.z);
        const auto hit = fixture.world.castRay(place, {0.0f, -1.0f, 0.0f}, 2.0f);
        REQUIRE(hit.has_value());
        CHECK((hit->surface == surface));
    }
}

TEST_CASE("import::buildCollision: a cooked shape answers the rays like the one made while the program runs")
{
    PhysicsFixture fixture;
    const MeshShapes made = buildCollision(sphereMesh(1.0f));
    const std::vector<std::byte> file =
        import::writeCookedCollision(import::saveCollision(made), Hash128{1, 2});
    const std::optional<assets::CookedCollision> cooked = assets::readCookedCollision(file, "test");
    REQUIRE(cooked.has_value());
    CHECK(cooked->format == CollisionShape::formatVersion());
    const std::array<std::array<CollisionShape, 2>, 2> pairs = {
        {{made.surface, CollisionShape::load(cooked->surface).value_or(CollisionShape())},
         {made.solid, CollisionShape::load(cooked->solid).value_or(CollisionShape())}}};
    for (const std::array<CollisionShape, 2>& pair : pairs)
    {
        REQUIRE(pair[1].isValid());
        std::array<std::vector<QueryHit>, 2> hits;
        for (usize i = 0; i < 2; ++i)
        {
            BodyDesc desc;
            desc.shape = pair[i];
            const physics::BodyId body = fixture.world.createBody(desc);
            for (u32 ray = 0; ray < 500; ++ray)
            {
                const f32 angle = static_cast<f32>(ray) * 0.61f;
                const Vec3 from(3.0f * std::cos(angle), std::sin(angle * 0.37f) * 2.0f,
                                3.0f * std::sin(angle));
                if (const auto hit = fixture.world.castRay(from, glm::normalize(-from), 10.0f))
                {
                    hits[i].push_back(*hit);
                }
            }
            fixture.world.destroyBody(body);
        }
        REQUIRE(hits[0].size() == 500);
        REQUIRE(hits[1].size() == 500);
        for (usize ray = 0; ray < hits[0].size(); ++ray)
        {
            CAPTURE(ray);
            CHECK(hits[0][ray].distance == hits[1][ray].distance);
            CHECK((hits[0][ray].normal == hits[1][ray].normal));
            // And where the ball is.
            CHECK(glm::length(hits[0][ray].position) == doctest::Approx(1.0f).epsilon(0.03));
        }
    }
}

TEST_CASE("import::largestScales: the largest of each mesh, on any axis")
{
    assets::SceneAsset asset;
    asset.meshes.resize(3);
    for (const auto& [mesh, scale] :
         {std::pair{0u, Vec3(0.01f)}, std::pair{0u, Vec3(0.02f, 0.03f, 0.01f)}, std::pair{1u, Vec3(-2.0f)}})
    {
        assets::Node& node = asset.nodes.emplace_back();
        node.mesh = mesh;
        node.worldTransform = {scale.x, 0, 0, 0, 0, scale.y, 0, 0, 0, 0, scale.z, 0, 5, 6, 7, 1};
    }
    asset.nodes.emplace_back(); // without a mesh
    const std::vector<f32> scales = import::largestScales(asset);
    REQUIRE(scales.size() == 3);
    CHECK(scales[0] == doctest::Approx(0.03f));
    CHECK(scales[1] == doctest::Approx(2.0f));
    CHECK(scales[2] == 1.0f);
}
