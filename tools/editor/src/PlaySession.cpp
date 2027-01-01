// SPDX-License-Identifier: MIT
#include "PlaySession.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

#include "LevelScene.h"
#include "ModelLibrary.h"
#include "kay/assets/CookedAssets.h"
#include "kay/core/Assert.h"
#include "kay/core/Guid.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/game/Body.h"
#include "kay/game/CharacterCameras.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneBodies.h"

namespace kay::editor
{
namespace
{

// How far below the start is out of the level: who falls there goes back.
constexpr f32 kFallDepth = 20.0f; // meters

[[nodiscard]] physics::PhysicsWorldDesc physicsWorldFor(const scene::Level& level)
{
    physics::PhysicsWorldDesc desc;
    desc.maxBodies += static_cast<u32>(level.nodes.size());
    return desc;
}

// The shapes of the meshes that the level places, which kay-cook has made, at their numbers in the library.
[[nodiscard]] std::vector<physics::MeshShapes> loadShapes(const PlayDesc& desc)
{
    assets::CookedScene used; // as far as loadCollision reads it
    std::vector<u32> numbers;
    std::unordered_set<u32> seen;
    for (const scene::LevelNode& node : desc.level->nodes)
    {
        const LibraryMesh* const mesh = desc.library->find(node.mesh);
        if (mesh != nullptr && seen.insert(mesh->number).second)
        {
            used.meshes.push_back(node.mesh);
            used.asset.meshes.emplace_back().name = mesh->name;
            numbers.push_back(mesh->number);
        }
    }
    std::vector<physics::MeshShapes> loaded = game::loadCollision(*desc.files, desc.cookedFolder, used);
    std::vector<physics::MeshShapes> shapes;
    if (!numbers.empty())
    {
        shapes.resize(usize{*std::ranges::max_element(numbers)} + 1);
    }
    for (usize i = 0; i < numbers.size(); ++i)
    {
        shapes[numbers[i]] = std::move(loaded[i]);
    }
    return shapes;
}

} // namespace

PlaySession::PlaySession(const PlayDesc& desc) : m_physics(*desc.jobs, physicsWorldFor(*desc.level))
{
    KAY_PROFILE_ZONE("Start to play");
    const Stopwatch stopwatch;
    game::registerComponents(m_scene.world());
    m_scene.camera() = desc.camera;
    m_entities = addLevel(m_scene, *desc.level, *desc.library, *desc.lightmaps);
    m_scene.updateTransforms();
    addBodies(desc);
    if (!desc.fromCamera)
    {
        placeCamera(m_scene.camera(), *desc.level, m_scene, m_entities, meshBounds(m_scene));
    }

    const game::CharacterDesc character;
    const math::Vec3& eyes = m_scene.camera().position;
    if (const auto feet = game::findStandingPlace(m_physics, character.body, eyes))
    {
        m_start = *feet;
        addPlayer(*feet);
    }
    else
    {
        logWarn("Nobody can stand at {:.2f},{:.2f},{:.2f}: the camera flies", eyes.x, eyes.y, eyes.z);
    }
    m_scene.updateTransforms();
    logInfo("The level is ready to play in {:.0f} ms: {} nodes, {} bodies", stopwatch.elapsedMilliseconds(),
            m_entities.size(), m_physics.stats().bodyCount);
}

void PlaySession::addBodies(const PlayDesc& desc)
{
    const std::vector<physics::MeshShapes> shapes = loadShapes(desc);
    const std::vector<scene::LevelNode>& levelNodes = desc.level->nodes;
    std::vector<assets::Node> nodes(levelNodes.size());
    for (usize i = 0; i < nodes.size(); ++i)
    {
        const LibraryMesh* const mesh = desc.library->find(levelNodes[i].mesh);
        nodes[i].mass = levelNodes[i].mass;
        nodes[i].mesh = mesh != nullptr ? mesh->number : assets::kNoIndex;
    }
    game::addMovableBodies(m_scene.world(), m_physics, nodes, m_entities, shapes);
    game::addMeshBodies(m_scene.world(), m_physics, shapes);
}

void PlaySession::addPlayer(const math::Vec3& feet)
{
    scene::EntityDesc desc;
    desc.name = "Player";
    desc.transform = glm::rotate(glm::translate(math::Mat4(1.0f), feet), m_scene.camera().yaw,
                                 math::Vec3(0.0f, 1.0f, 0.0f));
    m_player = m_scene.createEntity(desc);
    game::addCharacter(m_scene.world(), m_physics, m_player);
    m_scene.camera().position = character()->eyes(1.0f);
}

const game::Character* PlaySession::character() const
{
    return m_scene.world().get<game::Character>(m_player);
}

void PlaySession::update(u64 frameNanoseconds, const Controls& controls)
{
    KAY_PROFILE_ZONE("Play");
    const Stopwatch stopwatch;
    scene::Camera& camera = m_scene.camera();
    if (isWalking())
    {
        game::turnCamera(camera, controls.actions.state(controls.player.look).value);
    }
    const u32 steps = m_clock.advance(frameNanoseconds, controls.time);
    for (u32 i = 0; i < steps; ++i)
    {
        controls.actions.beginStep();
        step(controls);
    }
    if (steps == 0 && controls.time.paused)
    {
        controls.actions.beginStep(); // what the keys ask for meanwhile is not for later
    }
    game::interpolateMotion(m_scene.world(), m_clock.alpha());
    if (const game::Character* const who = character())
    {
        camera.position = who->eyes(m_clock.alpha());
        camera.verticalFov = math::radians(controls.settings.fieldOfView);
    }
    m_scene.updateTransforms();
    m_milliseconds = stopwatch.elapsedMilliseconds();
}

void PlaySession::step(const Controls& controls)
{
    KAY_PROFILE_ZONE("Step");
    scene::World& world = m_scene.world();
    game::beginStep(world);
    if (isWalking() && character()->body().position().y < m_start.y - kFallDepth)
    {
        world.destroy(m_player);
        addPlayer(m_start);
    }
    if (auto* const who = world.get<game::Character>(m_player))
    {
        who->setInput(game::characterInput(controls.actions, controls.player, m_scene.camera().yaw));
        who->movement() = controls.settings.movement;
    }
    game::stepPhysics(world, m_physics);
}

} // namespace kay::editor
