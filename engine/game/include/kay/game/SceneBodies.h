// SPDX-License-Identifier: MIT
// How the meshes of a scene become solid: the shapes that kay-cook has made for them, and a body for each
// entity that shows one.
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::game
{

// Reads the shapes of the meshes of `scene`, which assets::openCookedScene has read from `folder`: one for
// each of its meshes, in order. Those of a mesh without a surface are not valid, and neither are those whose
// file cannot be read: the log says why. It needs a physics::PhysicsLibrary.
[[nodiscard]] std::vector<physics::MeshShapes>
loadCollision(const io::FileSystem& files, std::string_view folder, const assets::CookedScene& scene);

// Gives a body that the physics moves (addBody) to the entities of the nodes with a mass, such as the chairs
// of a room: entities[i] is the one of nodes[i], as scene::Scene::addAsset returns them, and shapes[i] is of
// the mesh `i` of the asset. They are asleep where the scene has them, and cost nothing until something
// touches them. An entity with a Motion, which the game moves, gets none. Returns how many it has made.
// Before addMeshBodies, which would make them stand still.
u32 addMovableBodies(scene::World& world, physics::PhysicsWorld& physics, std::span<const assets::Node> nodes,
                     std::span<const scene::Entity> entities, std::span<const physics::MeshShapes> shapes);

// Gives a body (addBody) to every entity that has a scene::MeshInstance and none yet. The shapes of the mesh
// `i` of the world are shapes[i - firstMesh], as in scene::AssetPlacement; a mesh that is not there, or whose
// shapes are not valid, stops nobody. An entity with a Motion, which the game moves, gets a kinematic body
// with the solid shape; the others a static one with the surface. What follows an entity that the physics
// moves, such as the plant of a pot, stays without. Returns how many bodies it has made.
u32 addMeshBodies(scene::World& world, physics::PhysicsWorld& physics,
                  std::span<const physics::MeshShapes> shapes, u32 firstMesh = 0);

} // namespace kay::game
