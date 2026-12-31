// SPDX-License-Identifier: MIT
#include "kay/game/SceneBodies.h"

#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "kay/assets/CookedFile.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/Motion.h"
#include "kay/scene/Components.h"

namespace kay::game
{
namespace
{

// No bytes: no shape.
[[nodiscard]] physics::CollisionShape loadShape(std::span<const std::byte> bytes)
{
    if (bytes.empty())
    {
        return {};
    }
    return physics::CollisionShape::load(bytes).value_or(physics::CollisionShape());
}

// Whether the physics moves something that `entity` depends on.
[[nodiscard]] bool followsPhysics(const scene::World& world, scene::Entity entity)
{
    for (entity = world.parent(entity); entity.isValid(); entity = world.parent(entity))
    {
        const Body* const body = world.get<Body>(entity);
        if (body != nullptr && body->motion() == physics::BodyMotion::Dynamic)
        {
            return true;
        }
    }
    return false;
}

} // namespace

std::vector<physics::MeshShapes> loadCollision(const io::FileSystem& files, std::string_view folder,
                                               const assets::CookedScene& scene)
{
    KAY_PROFILE_ZONE("Load the collision shapes");
    std::vector<physics::MeshShapes> shapes(scene.meshes.size());
    for (usize i = 0; i < shapes.size(); ++i)
    {
        const std::string path =
            std::format("{}/{}", folder,
                        assets::cookedFileName(assets::cookedCollisionGuid(scene.meshes[i]),
                                               assets::CookedKind::Collision));
        const std::optional<std::vector<std::byte>> file = files.readFile(path);
        if (!file)
        {
            continue; // already logged why
        }
        const std::optional<assets::CookedCollision> collision =
            assets::readCookedCollision(*file, scene.asset.meshes[i].name);
        if (!collision)
        {
            continue; // already logged why
        }
        if (collision->format != physics::CollisionShape::formatVersion())
        {
            logError("The collision shapes '{}' are of another version of the physics library: cook the "
                     "content again",
                     path);
            continue;
        }
        shapes[i] = {loadShape(collision->surface), loadShape(collision->solid)};
    }
    return shapes;
}

u32 addMovableBodies(scene::World& world, physics::PhysicsWorld& physics, std::span<const assets::Node> nodes,
                     std::span<const scene::Entity> entities, std::span<const physics::MeshShapes> shapes)
{
    KAY_ASSERT_MSG(nodes.size() == entities.size(), "addMovableBodies: one entity for each node");
    KAY_PROFILE_ZONE("Add the bodies of what moves");
    u32 count = 0;
    for (usize i = 0; i < nodes.size(); ++i)
    {
        const assets::Node& node = nodes[i];
        if (node.mass <= 0.0f || node.mesh >= shapes.size() || !shapes[node.mesh].solid.isValid() ||
            world.has<Motion>(entities[i]))
        {
            continue;
        }
        physics::BodyDesc desc;
        desc.shape = shapes[node.mesh].solid;
        desc.motion = physics::BodyMotion::Dynamic;
        desc.layer = physics::CollisionLayer::Dynamic;
        desc.mass = node.mass;
        desc.asleep = true;
        count += addBody(world, physics, entities[i], std::move(desc)) ? 1u : 0u;
    }
    return count;
}

u32 addMeshBodies(scene::World& world, physics::PhysicsWorld& physics,
                  std::span<const physics::MeshShapes> shapes, u32 firstMesh)
{
    KAY_PROFILE_ZONE("Add the bodies of the meshes");
    // Those to make, since a query cannot add components.
    std::vector<std::pair<scene::Entity, physics::BodyDesc>> bodies;
    world.each<const scene::MeshInstance>(
        [&](scene::Entity entity, const scene::MeshInstance& instance)
        {
            // A mesh before the first one becomes a number past the last.
            const u32 index = instance.mesh() - firstMesh;
            if (index >= shapes.size() || !world.has<scene::Transform>(entity) || world.has<Body>(entity) ||
                followsPhysics(world, entity))
            {
                return;
            }
            const bool moves = world.has<Motion>(entity);
            physics::BodyDesc desc;
            desc.shape = moves ? shapes[index].solid : shapes[index].surface;
            desc.motion = moves ? physics::BodyMotion::Kinematic : physics::BodyMotion::Static;
            desc.layer = moves ? physics::CollisionLayer::Dynamic : physics::CollisionLayer::Static;
            if (desc.shape.isValid())
            {
                bodies.emplace_back(entity, std::move(desc));
            }
        });
    u32 count = 0;
    for (auto& [entity, desc] : bodies)
    {
        count += addBody(world, physics, entity, std::move(desc)) ? 1u : 0u;
    }
    physics.optimize();
    return count;
}

} // namespace kay::game
