// SPDX-License-Identifier: MIT
#include "PhysicsScene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Pose.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{
namespace
{

using math::Mat4;
using math::Vec3;

// The floor, around the origin at y = 0, with a wall on three sides and, towards the camera, a border that
// keeps on it what rolls.
constexpr f32 kFloorWidth = 16.0f; // along X
constexpr f32 kFloorDepth = 14.0f; // along Z
constexpr f32 kFloorThickness = 0.2f;
constexpr f32 kBorderHeight = 0.4f;
constexpr f32 kWallHeight = 3.4f;
constexpr f32 kWallThickness = 0.2f;
// What goes over them, and falls below this height, does not come back.
constexpr f32 kLowestY = -10.0f;

// The ramp goes down towards +Z, on the left.
constexpr f32 kRampX = -5.6f;
constexpr f32 kRampWidth = 2.6f;
constexpr f32 kRampLength = 6.0f;
constexpr f32 kRampAngle = math::radians(24.0f);
constexpr f32 kRampEndZ = 0.6f; // where it meets the floor

constexpr f32 kCrateSide = 0.5f;
constexpr f32 kCrateMass = 6.0f; // kilograms: empty, so that a ball can move them
constexpr f32 kRollerRadius = 0.22f;
constexpr f32 kCapsuleHalfHeight = 0.2f;
constexpr Vec3 kPlatformSize{2.2f, 0.2f, 2.2f};

constexpr f32 kPyramidX = 0.6f;
constexpr f32 kPyramidZ = -3.6f;
constexpr u32 kPyramidRows = 7;
constexpr f32 kTowerX = -2.6f;
constexpr f32 kTowerZ = 0.2f;
constexpr u32 kTowerCrates = 9;
// Each crate of the tower sticks out this much from the one below: more than it can bear.
constexpr f32 kTowerLean = 0.13f;

// The meshes of the asset, in order; each has the material, or the two, of its color.
enum class Mesh : u32
{
    Floor,
    Border,
    BackWall,
    SideWall,
    Ramp,
    RampSide,
    Crate,
    DarkCrate,
    Sphere,
    Capsule,
    Gem,  // twenty faces
    Drum, // a prism with ten sides
    Platform,
    Ball,
};

[[nodiscard]] constexpr u32 indexOf(Mesh mesh)
{
    return static_cast<u32>(mesh);
}

// The slices and the bands of the round meshes. An odd number of bands leaves one across the equator, which
// becomes the side of the capsule.
constexpr u32 kSlices = 32;
constexpr u32 kStacks = 17;
// The colored stripes of the round meshes, which show how they turn.
constexpr u32 kStripes = 8;

[[nodiscard]] u32 addMaterial(assets::SceneAsset& asset, std::string name, const Vec3& color, f32 roughness)
{
    assets::Material& material = asset.materials.emplace_back();
    material.name = std::move(name);
    material.baseColorFactor = {color.r, color.g, color.b, 1.0f};
    material.metallicFactor = 0.0f;
    material.roughnessFactor = roughness;
    return static_cast<u32>(asset.materials.size() - 1);
}

// The meshes are added in the order of Mesh.
assets::SceneMesh& addMesh(assets::SceneAsset& asset, Mesh which, std::string name)
{
    KAY_ASSERT(asset.meshes.size() == indexOf(which));
    assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = std::move(name);
    return mesh;
}

void addPart(assets::SceneMesh& mesh, std::span<const u32> indices, u32 material)
{
    assets::MeshPart& part = mesh.parts.emplace_back();
    part.firstIndex = static_cast<u32>(mesh.indices.size());
    part.indexCount = static_cast<u32>(indices.size());
    part.material = material;
    mesh.indices.insert(mesh.indices.end(), indices.begin(), indices.end());
}

// A box around the origin.
void addBox(assets::SceneAsset& asset, Mesh which, std::string name, const Vec3& size, u32 material)
{
    assets::SceneMesh& mesh = addMesh(asset, which, std::move(name));
    const assets::Mesh cube = assets::makeCube(1.0f);
    mesh.vertices = cube.vertices;
    for (assets::MeshVertex& vertex : mesh.vertices)
    {
        for (usize axis = 0; axis < 3; ++axis)
        {
            vertex.position[axis] *= size[static_cast<int>(axis)];
        }
    }
    addPart(mesh, std::vector<u32>(cube.indices.begin(), cube.indices.end()), material);
    assets::computeBounds(mesh);
}

// A sphere in stripes of two colors, or, with `halfHeight`, a capsule along Y: its two halves, moved apart.
void addRound(assets::SceneAsset& asset, Mesh which, std::string name, f32 radius, f32 halfHeight,
              const std::array<u32, 2>& materials)
{
    assets::SceneMesh& mesh = addMesh(asset, which, std::move(name));
    const assets::Mesh sphere = assets::makeSphere(radius, kSlices, kStacks);
    mesh.vertices = sphere.vertices;
    for (assets::MeshVertex& vertex : mesh.vertices)
    {
        vertex.position[1] += vertex.position[1] > 0.0f ? halfHeight : -halfHeight;
    }
    std::array<std::vector<u32>, 2> stripes;
    for (usize i = 0; i + 2 < sphere.indices.size(); i += 3)
    {
        f32 u = 0.0f; // around the axis, from 0 to 1
        for (usize corner = 0; corner < 3; ++corner)
        {
            u += mesh.vertices[sphere.indices[i + corner]].uv[0] / 3.0f;
        }
        std::vector<u32>& stripe = stripes[static_cast<u32>(u * static_cast<f32>(kStripes)) % 2];
        stripe.insert(stripe.end(), {sphere.indices[i], sphere.indices[i + 1], sphere.indices[i + 2]});
    }
    for (usize i = 0; i < stripes.size(); ++i)
    {
        addPart(mesh, stripes[i], materials[i]);
    }
    assets::computeBounds(mesh);
}

// A convex solid around the origin, with flat faces: the corners of each, in order around it.
void addSolid(assets::SceneAsset& asset, Mesh which, std::string name, std::span<const Vec3> corners,
              std::span<const std::vector<u32>> faces, u32 material)
{
    assets::SceneMesh& mesh = addMesh(asset, which, std::move(name));
    std::vector<u32> indices;
    for (const std::vector<u32>& face : faces)
    {
        Vec3 normal = glm::normalize(
            glm::cross(corners[face[1]] - corners[face[0]], corners[face[2]] - corners[face[0]]));
        // The origin is inside: the side away from it is the front.
        const bool reversed = glm::dot(normal, corners[face[0]]) < 0.0f;
        normal = reversed ? -normal : normal;
        const auto first = static_cast<u32>(mesh.vertices.size());
        for (const u32 corner : face)
        {
            assets::MeshVertex& vertex = mesh.vertices.emplace_back();
            vertex.position = {corners[corner].x, corners[corner].y, corners[corner].z};
            vertex.normal = {normal.x, normal.y, normal.z};
        }
        for (u32 i = 2; i < face.size(); ++i)
        {
            const std::array<u32, 3> triangle = reversed
                                                    ? std::array<u32, 3>{first, first + i, first + i - 1}
                                                    : std::array<u32, 3>{first, first + i - 1, first + i};
            indices.insert(indices.end(), triangle.begin(), triangle.end());
        }
    }
    addPart(mesh, indices, material);
    assets::computeBounds(mesh);
}

// The regular solid with twenty faces, of which `radius` is the distance of the corners from the center.
void addGem(assets::SceneAsset& asset, f32 radius, u32 material)
{
    const f32 golden = (1.0f + std::sqrt(5.0f)) * 0.5f;
    const f32 scale = radius / std::sqrt(1.0f + golden * golden);
    std::vector<Vec3> corners;
    for (const f32 a : {-1.0f, 1.0f})
    {
        for (const f32 b : {-golden, golden})
        {
            corners.push_back(scale * Vec3(a, b, 0.0f));
            corners.push_back(scale * Vec3(0.0f, a, b));
            corners.push_back(scale * Vec3(b, 0.0f, a));
        }
    }
    // A face for every three corners that are neighbors, at the shortest distance.
    std::vector<std::vector<u32>> faces;
    const auto areNear = [&corners, scale](u32 a, u32 b)
    {
        return glm::distance(corners[a], corners[b]) < 2.1f * scale;
    };
    const auto count = static_cast<u32>(corners.size());
    for (u32 a = 0; a < count; ++a)
    {
        for (u32 b = a + 1; b < count; ++b)
        {
            for (u32 c = b + 1; c < count; ++c)
            {
                if (areNear(a, b) && areNear(b, c) && areNear(a, c))
                {
                    faces.push_back({a, b, c});
                }
            }
        }
    }
    addSolid(asset, Mesh::Gem, "Gem", corners, faces, material);
}

// A prism along X. With fewer sides it would lie on one of them instead of rolling down the ramp.
void addDrum(assets::SceneAsset& asset, f32 radius, f32 halfLength, u32 material)
{
    constexpr u32 kSides = 10;
    std::vector<Vec3> corners;
    std::vector<std::vector<u32>> faces(2);
    for (u32 i = 0; i < kSides; ++i)
    {
        const f32 angle = 2.0f * math::kPi * static_cast<f32>(i) / static_cast<f32>(kSides);
        const f32 y = radius * std::sin(angle);
        const f32 z = radius * std::cos(angle);
        corners.emplace_back(-halfLength, y, z);
        corners.emplace_back(halfLength, y, z);
        const u32 next = (i + 1) % kSides;
        faces[0].push_back(2 * i);
        faces[1].push_back(2 * i + 1);
        faces.push_back({2 * i, 2 * next, 2 * next + 1, 2 * i + 1});
    }
    addSolid(asset, Mesh::Drum, "Drum", corners, faces, material);
}

void addNode(assets::SceneAsset& asset, std::string name, Mesh mesh, const Mat4& place)
{
    assets::Node& node = asset.nodes.emplace_back();
    node.name = std::move(name);
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            node.localTransform[static_cast<usize>(4 * column + row)] = place[column][row];
        }
    }
    node.worldTransform = node.localTransform;
    node.mesh = indexOf(mesh);
}

[[nodiscard]] Mat4 at(const Vec3& position)
{
    return glm::translate(Mat4(1.0f), position);
}

// The frame of the ramp: its origin in the middle of the upper side, Y out of it, and Z down along it.
[[nodiscard]] Mat4 rampFrame()
{
    const Vec3 middle(kRampX, std::sin(kRampAngle) * kRampLength * 0.5f,
                      kRampEndZ - std::cos(kRampAngle) * kRampLength * 0.5f);
    return glm::rotate(at(middle), kRampAngle, Vec3(1.0f, 0.0f, 0.0f));
}

[[nodiscard]] import::PlacedLight light(std::string name, assets::LightType type, f32 intensity,
                                        const Vec3& color, const Vec3& position, const Vec3& target)
{
    import::PlacedLight placed;
    placed.light.name = std::move(name);
    placed.light.type = type;
    placed.light.intensity = intensity;
    placed.light.color = {color.r, color.g, color.b};
    const Vec3 direction = glm::normalize(target - position);
    placed.position = {position.x, position.y, position.z};
    placed.direction = {direction.x, direction.y, direction.z};
    return placed;
}

[[nodiscard]] physics::BodyDesc fallingBody(f32 mass)
{
    physics::BodyDesc desc;
    desc.motion = physics::BodyMotion::Dynamic;
    desc.layer = physics::CollisionLayer::Dynamic;
    desc.mass = mass;
    return desc;
}

} // namespace

SceneSetup makePhysicsScene()
{
    SceneSetup setup;
    setup.name = kPhysicsSceneName;
    assets::SceneAsset& asset = setup.asset;

    const u32 concrete = addMaterial(asset, "Concrete", {0.32f, 0.32f, 0.33f}, 0.8f);
    const u32 plaster = addMaterial(asset, "Plaster", {0.42f, 0.44f, 0.47f}, 0.9f);
    const u32 steel = addMaterial(asset, "Painted steel", {0.10f, 0.12f, 0.15f}, 0.5f);
    const u32 wood = addMaterial(asset, "Wood", {0.52f, 0.27f, 0.10f}, 0.7f);
    const u32 darkWood = addMaterial(asset, "Dark wood", {0.30f, 0.13f, 0.05f}, 0.7f);
    const u32 white = addMaterial(asset, "White", {0.80f, 0.80f, 0.78f}, 0.3f);
    const u32 red = addMaterial(asset, "Red", {0.62f, 0.04f, 0.03f}, 0.3f);
    const u32 green = addMaterial(asset, "Green", {0.05f, 0.38f, 0.10f}, 0.3f);
    const u32 violet = addMaterial(asset, "Violet", {0.28f, 0.07f, 0.50f}, 0.3f);
    const u32 yellow = addMaterial(asset, "Yellow", {0.75f, 0.48f, 0.03f}, 0.4f);
    const u32 blue = addMaterial(asset, "Blue", {0.03f, 0.18f, 0.60f}, 0.4f);

    addBox(asset, Mesh::Floor, "Floor", {kFloorWidth, kFloorThickness, kFloorDepth}, concrete);
    const f32 outerWidth = kFloorWidth + 2.0f * kWallThickness;
    addBox(asset, Mesh::Border, "Border", {outerWidth, kBorderHeight, kWallThickness}, steel);
    addBox(asset, Mesh::BackWall, "Back wall", {outerWidth, kWallHeight, kWallThickness}, plaster);
    addBox(asset, Mesh::SideWall, "Side wall", {kWallThickness, kWallHeight, kFloorDepth}, plaster);
    addBox(asset, Mesh::Ramp, "Ramp", {kRampWidth, 0.1f, kRampLength}, steel);
    addBox(asset, Mesh::RampSide, "Ramp side", {0.1f, 0.4f, kRampLength}, steel);
    addBox(asset, Mesh::Crate, "Crate", Vec3(kCrateSide), wood);
    addBox(asset, Mesh::DarkCrate, "Dark crate", Vec3(kCrateSide), darkWood);
    addRound(asset, Mesh::Sphere, "Sphere", kRollerRadius, 0.0f, {red, white});
    addRound(asset, Mesh::Capsule, "Capsule", kRollerRadius, kCapsuleHalfHeight, {green, white});
    addGem(asset, 1.15f * kRollerRadius, violet);
    addDrum(asset, 1.1f * kRollerRadius, 0.18f, yellow);
    addBox(asset, Mesh::Platform, "Platform", kPlatformSize, blue);
    addRound(asset, Mesh::Ball, "Ball", PhysicsPlayground::kBallRadius, 0.0f, {white, blue});

    addNode(asset, "Floor", Mesh::Floor, at({0.0f, -0.5f * kFloorThickness, 0.0f}));
    addNode(asset, "Border", Mesh::Border,
            at({0.0f, 0.5f * kBorderHeight - kFloorThickness, 0.5f * (kFloorDepth + kWallThickness)}));
    const f32 wallY = 0.5f * kWallHeight - kFloorThickness;
    addNode(asset, "Back wall", Mesh::BackWall, at({0.0f, wallY, -0.5f * (kFloorDepth + kWallThickness)}));
    for (const f32 side : {-1.0f, 1.0f})
    {
        addNode(asset, side < 0.0f ? "Left wall" : "Right wall", Mesh::SideWall,
                at({side * 0.5f * (kFloorWidth + kWallThickness), wallY, 0.0f}));
        addNode(asset, side < 0.0f ? "Left ramp side" : "Right ramp side", Mesh::RampSide,
                rampFrame() * at({side * 0.5f * (kRampWidth + 0.1f), 0.1f, 0.0f}));
    }
    addNode(asset, "Ramp", Mesh::Ramp, rampFrame() * at({0.0f, -0.05f, 0.0f}));

    // The first casts the shadow; the other only fills it, from the opposite side.
    import::PlacedLight lamp = light("Lamp", assets::LightType::Spot, 24000.0f, {1.0f, 0.93f, 0.82f},
                                     {3.0f, 10.0f, 4.5f}, {0.0f, 0.0f, 0.0f});
    lamp.light.innerConeAngle = math::radians(46.0f);
    lamp.light.outerConeAngle = math::radians(56.0f);
    lamp.light.castsShadow = true;
    setup.lights.push_back(std::move(lamp));
    setup.lights.push_back(light("Sky", assets::LightType::Directional, 45.0f, {0.75f, 0.86f, 1.0f},
                                 {-4.0f, 8.0f, 3.0f}, Vec3(0.0f)));

    setup.start.position = {0.4f, 4.4f, 10.8f};
    setup.start.target = {0.0f, 0.7f, -1.0f};
    return setup;
}

void updateShuttles(scene::World& world)
{
    world.each<Shuttle, game::Motion>(
        [](Shuttle& shuttle, game::Motion& motion)
        {
            shuttle.elapsed = std::fmod(shuttle.elapsed + game::kStepSeconds, shuttle.seconds);
            const f32 way = 0.5f - 0.5f * std::cos(2.0f * math::kPi * shuttle.elapsed / shuttle.seconds);
            math::Pose pose = motion.current();
            pose.position = glm::mix(shuttle.from, shuttle.to, way);
            motion.move(pose);
        });
}

PhysicsPlayground::PhysicsPlayground(scene::Scene& scene, physics::PhysicsWorld& physics,
                                     std::span<const physics::MeshShapes> shapes, u32 firstMesh)
    : m_scene(&scene), m_physics(&physics), m_firstMesh(firstMesh)
{
    KAY_ASSERT_MSG(shapes.size() == indexOf(Mesh::Ball) + 1, "These are not the shapes of this scene");
    for (const physics::MeshShapes& mesh : shapes)
    {
        m_shapes.push_back(mesh.solid);
        m_bounds.push_back(mesh.solid.bounds());
    }
    // The hull of a round mesh has flat sides, and would not roll as well.
    m_shapes[indexOf(Mesh::Sphere)] = physics::CollisionShape::sphere(kRollerRadius);
    m_shapes[indexOf(Mesh::Capsule)] = physics::CollisionShape::capsule(kRollerRadius, kCapsuleHalfHeight);
    m_shapes[indexOf(Mesh::Ball)] = physics::CollisionShape::sphere(kBallRadius);
    placeObjects();
}

void PhysicsPlayground::reset()
{
    for (std::vector<scene::Entity>* entities : {&m_objects, &m_balls})
    {
        for (const scene::Entity entity : *entities)
        {
            m_scene->world().destroy(entity); // with its body
        }
        entities->clear();
    }
    placeObjects();
}

void PhysicsPlayground::throwBall(const scene::Camera& camera)
{
    if (m_balls.size() == kMaxBalls)
    {
        m_scene->world().destroy(m_balls.front());
        m_balls.erase(m_balls.begin());
    }
    const Vec3 forward = camera.forward();
    physics::BodyDesc desc = fallingBody(kBallMass);
    desc.fast = true;
    desc.restitution = 0.3f;
    const scene::Entity ball = add("Ball", indexOf(Mesh::Ball), at(camera.position + forward * 0.5f), desc);
    m_balls.push_back(ball);
    if (const auto* const body = m_scene->world().get<game::Body>(ball))
    {
        m_physics->setLinearVelocity(body->id(), forward * kBallSpeed);
    }
}

void PhysicsPlayground::update()
{
    for (std::vector<scene::Entity>* entities : {&m_objects, &m_balls})
    {
        std::erase_if(*entities,
                      [this](scene::Entity entity)
                      {
                          const auto* const motion = m_scene->world().get<game::Motion>(entity);
                          const bool fallen = motion == nullptr || motion->current().position.y < kLowestY;
                          if (fallen)
                          {
                              m_scene->world().destroy(entity);
                          }
                          return fallen;
                      });
    }
}

void PhysicsPlayground::placeObjects()
{
    KAY_PROFILE_ZONE("Place the objects");
    const auto addObject =
        [this](std::string name, Mesh mesh, const Mat4& place, const physics::BodyDesc& desc)
    {
        m_objects.push_back(add(std::move(name), indexOf(mesh), place, desc));
        return m_objects.back();
    };
    const auto crate = [](u32 number)
    {
        return number % 2 == 0 ? Mesh::Crate : Mesh::DarkCrate;
    };
    const physics::BodyDesc crateBody = fallingBody(kCrateMass);

    // A pyramid that waits for a ball.
    u32 number = 0;
    for (u32 row = 0; row < kPyramidRows; ++row)
    {
        const u32 crates = kPyramidRows - row;
        for (u32 i = 0; i < crates; ++i)
        {
            const f32 x = (static_cast<f32>(i) - 0.5f * static_cast<f32>(crates - 1)) * (kCrateSide + 0.02f);
            const f32 y = (static_cast<f32>(row) + 0.5f) * kCrateSide;
            addObject(std::format("Pyramid crate {}", ++number), crate(row + i),
                      at({kPyramidX + x, y, kPyramidZ}), crateBody);
        }
    }
    // A tower that leans too much to stand.
    for (u32 i = 0; i < kTowerCrates; ++i)
    {
        const f32 level = static_cast<f32>(i);
        addObject(std::format("Tower crate {}", i + 1), crate(i),
                  at({kTowerX + kTowerLean * level, (level + 0.5f) * kCrateSide, kTowerZ}), crateBody);
    }
    // What rolls down the ramp, in rows across it, the round ones in front.
    const std::array<std::pair<Mesh, const char*>, 4> rollers = {
        {{Mesh::Sphere, "Sphere"}, {Mesh::Capsule, "Capsule"}, {Mesh::Gem, "Gem"}, {Mesh::Drum, "Drum"}}};
    for (u32 row = 0; row < rollers.size(); ++row)
    {
        const auto& [mesh, name] = rollers[row];
        for (u32 i = 0; i < 3; ++i)
        {
            const Vec3 place((static_cast<f32>(i) - 1.0f) * 0.85f, 1.3f * kRollerRadius,
                             0.1f - 0.75f * static_cast<f32>(row));
            Mat4 frame = rampFrame() * at(place);
            if (mesh == Mesh::Capsule)
            {
                frame = glm::rotate(frame, 0.5f * math::kPi, Vec3(0.0f, 0.0f, 1.0f)); // lying across
            }
            addObject(std::format("{} {}", name, i + 1), mesh, frame, fallingBody(4.0f));
        }
    }
    // The platform, and what it carries.
    Shuttle shuttle;
    shuttle.from = {5.0f, 0.5f, 3.4f};
    shuttle.to = {5.0f, 2.0f, -3.2f};
    physics::BodyDesc platform;
    platform.motion = physics::BodyMotion::Kinematic;
    platform.layer = physics::CollisionLayer::Dynamic;
    platform.friction = 0.8f;
    const scene::Entity entity = addObject("Platform", Mesh::Platform, at(shuttle.from), platform);
    m_scene->world().add(entity, shuttle);
    const f32 top = shuttle.from.y + 0.5f * (kPlatformSize.y + kCrateSide);
    addObject("Platform crate 1", Mesh::Crate, at({4.6f, top, 3.1f}), crateBody);
    addObject("Platform crate 2", Mesh::DarkCrate, at({4.6f, top + kCrateSide, 3.1f}), crateBody);
    addObject("Platform crate 3", Mesh::DarkCrate, at({5.5f, top, 3.9f}), crateBody);
    m_physics->optimize();
}

scene::Entity PhysicsPlayground::add(std::string name, u32 mesh, const Mat4& place, physics::BodyDesc desc)
{
    scene::EntityDesc entityDesc;
    entityDesc.name = std::move(name);
    entityDesc.transform = place;
    const scene::Entity entity = m_scene->createEntity(entityDesc);
    m_scene->world().add(entity, scene::MeshInstance(m_firstMesh + mesh, m_bounds[mesh]));
    desc.shape = m_shapes[mesh];
    game::addBody(m_scene->world(), *m_physics, entity, std::move(desc)); // a failure is in the log
    return entity;
}

} // namespace kay::sandbox
