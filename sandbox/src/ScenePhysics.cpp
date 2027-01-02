// SPDX-License-Identifier: MIT
#include "ScenePhysics.h"

#include <algorithm>

#include <imgui.h>

#include "kay/core/JobSystem.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/SceneBodies.h"
#include "kay/import/CollisionBuilder.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{
namespace
{

constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;

} // namespace

std::vector<physics::MeshShapes> collisionShapes(const SceneSetup& setup, const io::FileSystem& files,
                                                 JobSystem& jobs)
{
    if (setup.cooked && (setup.cooked->scene || setup.cooked->level))
    {
        return game::loadCollision(files, kCookedPath, setup.cooked->parts);
    }
    KAY_PROFILE_ZONE("Build the collision shapes");
    const std::vector<assets::SceneMesh>& meshes = setup.asset.meshes;
    const std::vector<f32> scales = import::largestScales(setup.asset);
    std::vector<physics::MeshShapes> shapes(meshes.size());
    jobs.parallelFor(static_cast<u32>(meshes.size()), 1,
                     [&](u32 begin, u32 end, u32 /*thread*/)
                     {
                         for (u32 i = begin; i < end; ++i)
                         {
                             shapes[i] = import::buildCollision(
                                 meshes[i], scales[i],
                                 import::partSurfaces(meshes[i], setup.asset.materials));
                         }
                     });
    return shapes;
}

physics::PhysicsWorldDesc physicsWorldFor(const SceneSetup& setup)
{
    physics::PhysicsWorldDesc desc;
    desc.maxBodies += static_cast<u32>(setup.asset.nodes.size());
    return desc;
}

std::optional<LookedAt> lookAhead(const scene::Scene& scene, const physics::PhysicsWorld& physics)
{
    const scene::Camera& camera = scene.camera();
    const std::optional<physics::QueryHit> hit =
        physics.castRay(camera.position, camera.forward(), kLookDistance,
                        physics::kSolidLayers.without(physics::CollisionLayer::Character));
    if (!hit)
    {
        return std::nullopt;
    }
    LookedAt seen;
    seen.distance = hit->distance;
    if (const auto* const name = scene.world().get<scene::Name>(game::entityOf(hit->userData)))
    {
        seen.name = name->text;
    }
    return seen;
}

void throwBall(SharedGame& game, const scene::Scene& scene, const Player* player)
{
    const scene::Camera& camera = scene.camera();
    const bool isWalking = player != nullptr && player->isWalking();
    game.throwBall(isWalking ? player->hand(PhysicsPlayground::kBallRadius)
                             : PhysicsPlayground::startOfBall(camera),
                   camera.forward());
}

void drawPhysicsSection(const scene::Scene& scene, const physics::PhysicsWorld& physics,
                        const physics::PhysicsLibrary& library, f64 stepMilliseconds, SharedGame* game,
                        const Player* player)
{
    if (!ImGui::CollapsingHeader("Physics"))
    {
        return;
    }
    if (game != nullptr && game->playground() != nullptr)
    {
        if (ImGui::Button("Throw a ball"))
        {
            throwBall(*game, scene, player);
        }
        ImGui::SetItemTooltip("Where the camera looks. The keys are in the section \"Input\".");
        ImGui::SameLine();
        if (ImGui::Button("Put everything back"))
        {
            game->resetPlayground();
        }
        ImGui::Text("Balls %u of %u", game->playground()->ballCount(), PhysicsPlayground::kMaxBalls);
    }
    const physics::PhysicsStats stats = physics.stats();
    ImGui::Text("Bodies %u, moving %u", stats.bodyCount, stats.activeBodyCount);
    ImGui::Text("Step %.3f ms", stepMilliseconds);
    ImGui::SetItemTooltip("Of the CPU, 60 times per second of the game, with the copy of the bodies that "
                          "move into the scene.");
    ImGui::Text("Memory %.1f MiB", static_cast<f64>(library.memoryBytes()) / kBytesPerMiB);
    if (const std::optional<LookedAt> seen = lookAhead(scene, physics))
    {
        ImGui::Text("Ahead: %.*s, %.2f m", static_cast<int>(seen->name.size()), seen->name.data(),
                    static_cast<f64>(seen->distance));
    }
    else
    {
        ImGui::TextUnformatted("Ahead: nothing");
    }
    ImGui::SetItemTooltip("What is in the middle of the image. The collision shapes are in the section "
                          "\"Debug\".");
}

} // namespace kay::sandbox
