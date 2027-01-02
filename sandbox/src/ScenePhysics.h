// SPDX-License-Identifier: MIT
#pragma once

// What the sandbox does with the physics: the shapes of the meshes it shows, and the section "Physics" of the
// debug panel. Compiled into the tests too (tests/sandbox/).

#include <optional>
#include <string_view>
#include <vector>

#include "PhysicsScene.h"
#include "Player.h"
#include "SceneSetup.h"
#include "SharedGame.h"
#include "kay/core/Types.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Scene.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::sandbox
{

// The shapes of the meshes of `setup`, one for each: those that kay-cook has made, for a scene that comes
// from its files, or else made here, on the threads of `jobs`. It needs a physics::PhysicsLibrary.
[[nodiscard]] std::vector<physics::MeshShapes> collisionShapes(const SceneSetup& setup,
                                                               const io::FileSystem& files, JobSystem& jobs);

// The world for the bodies of `setup`: with room for one for each of its nodes, and for those that the game
// adds.
[[nodiscard]] physics::PhysicsWorldDesc physicsWorldFor(const SceneSetup& setup);

// How far the camera looks for something solid, in meters.
inline constexpr f32 kLookDistance = 100.0f;

// The body in the middle of the image.
struct LookedAt
{
    std::string_view name; // of its entity, in the scene; empty when it has none
    f32 distance = 0.0f;
};
[[nodiscard]] std::optional<LookedAt> lookAhead(const scene::Scene& scene,
                                                const physics::PhysicsWorld& physics);

// The section "Physics", in the current ImGui window. `stepMilliseconds` is the time of a step, averaged by
// the caller (GameLoop::shownPhysicsMilliseconds). With a `game` that has a playground, its buttons throw a
// ball and put everything back; the ball comes from the `player`, when there is one and it walks.
void drawPhysicsSection(const scene::Scene& scene, const physics::PhysicsWorld& physics,
                        const physics::PhysicsLibrary& library, f64 stepMilliseconds,
                        SharedGame* game = nullptr, const Player* player = nullptr);

// Throws a ball from the hand of the player who walks, or else from the camera.
void throwBall(SharedGame& game, const scene::Scene& scene, const Player* player);

} // namespace kay::sandbox
