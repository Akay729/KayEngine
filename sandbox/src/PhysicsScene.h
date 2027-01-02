// SPDX-License-Identifier: MIT
#pragma once

// The scene of --scene physics, made by the program as the spheres are: a place to see what the physics does
// and to put one's hands on it. Crates that fall and that wait to be knocked over, balls, capsules and convex
// solids that roll down a ramp, a platform that carries what is on it, and balls to throw; and, in front, a
// course for who walks (Player.h), with steps, stairs, slopes, a low passage and crates to push. Compiled
// into the tests too (tests/sandbox/).

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "SceneSetup.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Entity.h"
#include "kay/scene/Scene.h"
#include "kay/scene/World.h"

namespace kay::sandbox
{

// The name that --scene gives to it.
inline constexpr std::string_view kPhysicsSceneName = "physics";

// What does not move, its lights and where the camera starts. The meshes of what moves are there too, without
// a node: PhysicsPlayground places them.
[[nodiscard]] SceneSetup makePhysicsScene();

// The component of what the game takes from a place to another and back, slowing down at each.
struct Shuttle
{
    math::Vec3 from{0.0f}; // relative to the parent of the entity
    math::Vec3 to{0.0f};
    f32 seconds = 8.0f; // there and back
    f32 elapsed = 0.0f; // since it was last at `from`
};

// The component of each thing that PhysicsPlayground places: with it the other computers of a session know
// how to make the same.
struct PlaygroundObject
{
    u32 mesh = 0; // of the asset of makePhysicsScene
};
KAY_DESCRIBED(PlaygroundObject);

// The system of Shuttle, for the entities that have a game::Motion too.
void updateShuttles(scene::World& world);

// What moves in the scene of makePhysicsScene.
class PhysicsPlayground
{
public:
    // The most balls: one more takes the place of the first that was thrown.
    static constexpr u32 kMaxBalls = 64;
    static constexpr f32 kBallRadius = 0.2f; // meters
    static constexpr f32 kBallMass = 10.0f;  // kilograms
    static constexpr f32 kBallSpeed = 18.0f; // meters per second

    // Places everything. `scene` has the components of the GameLoop, and the asset of makePhysicsScene, whose
    // meshes start at `firstMesh` and have `shapes` (collisionShapes). It and `physics` must outlive the
    // playground.
    PhysicsPlayground(scene::Scene& scene, physics::PhysicsWorld& physics,
                      std::span<const physics::MeshShapes> shapes, u32 firstMesh);

    // Once per frame, after the steps of the game: takes away what has fallen out of the scene.
    void update();
    // Everything goes back to its place, and the balls go away.
    void reset();
    // Takes everything away.
    void clear();
    // Gives its mesh and a body to something that the host of a session has placed, and that only goes where
    // the host says (game::followHost). Nothing happens when `object` is none of this scene.
    void receive(scene::Entity entity, const PlaygroundObject& object);
    // Throws a ball that starts from `from`, its center, towards `direction`, which is unit.
    void throwBall(const math::Vec3& from, const math::Vec3& direction);
    // The same from the camera, where it looks.
    void throwBall(const scene::Camera& camera);
    // Far enough from it for the ball not to be cut by the near plane.
    [[nodiscard]] static math::Vec3 startOfBall(const scene::Camera& camera);

    [[nodiscard]] u32 objectCount() const { return static_cast<u32>(m_objects.size()); }
    [[nodiscard]] u32 ballCount() const { return static_cast<u32>(m_balls.size()); }

private:
    void placeObjects();
    // Gives to an entity the mesh `mesh` of the asset and a body made of `desc`.
    void equip(scene::Entity entity, u32 mesh, physics::BodyDesc desc);
    // A new entity with them.
    scene::Entity add(std::string name, u32 mesh, const math::Mat4& place, physics::BodyDesc desc);

    scene::Scene* m_scene;
    physics::PhysicsWorld* m_physics;
    std::vector<physics::CollisionShape> m_shapes; // for each mesh of the asset, the one of what moves
    std::vector<math::Aabb> m_bounds;              // of each mesh of the asset
    u32 m_firstMesh;
    std::vector<scene::Entity> m_objects;
    std::vector<scene::Entity> m_balls; // the first that was thrown first
};

} // namespace kay::sandbox
