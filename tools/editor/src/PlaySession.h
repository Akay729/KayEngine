// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterSettings.h"
#include "kay/game/FixedStepClock.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Entity.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::editor
{

class LightmapLibrary;
class ModelLibrary;

// Everything that it points to must outlive the session, but for the level, which is read only to make it.
struct PlayDesc
{
    const scene::Level* level = nullptr;
    const ModelLibrary* library = nullptr; // with the models of the level
    const LightmapLibrary* lightmaps = nullptr;
    const io::FileSystem* files = nullptr;
    JobSystem* jobs = nullptr;
    std::string_view cookedFolder; // of the shapes of the meshes: "content:/.cooked"
    scene::Camera camera;          // of the editor
    bool fromCamera = false;       // starts where the camera is, and not where the level says
};

// The level while somebody plays it in the editor: a scene of its own, and a physics world of its own, made
// from a copy of the level, where the same systems run as in the game, in the same fixed steps. What happens
// there ends with it: nothing of it goes back to the level, nor to the scene of the editor.
//
// Who plays is a game::Character seen through its eyes. Where nobody can stand, as in a level without a
// floor, the game runs all the same, and its camera belongs to the program.
//
// It needs a physics::PhysicsLibrary.
class PlaySession
{
public:
    explicit PlaySession(const PlayDesc& desc);
    // The bodies and the character keep the address of the physics.
    PlaySession(const PlaySession&) = delete;
    PlaySession& operator=(const PlaySession&) = delete;
    PlaySession(PlaySession&&) = delete;
    PlaySession& operator=(PlaySession&&) = delete;
    ~PlaySession() = default;

    // What the player does and how the game goes, all of it the program's.
    struct Controls
    {
        game::ActionMap& actions; // up to date (ActionMap::update)
        const game::CharacterActions& player;
        const game::CharacterSettings& settings;
        game::TimeControl& time;
    };
    // Once per frame: runs the steps due `frameNanoseconds` after the last call, then places everything for
    // the frame (Scene::updateTransforms), the camera of who walks included.
    void update(u64 frameNanoseconds, const Controls& controls);

    [[nodiscard]] scene::Scene& scene() { return m_scene; }
    [[nodiscard]] const scene::Scene& scene() const { return m_scene; }
    [[nodiscard]] physics::PhysicsWorld& physics() { return m_physics; }
    [[nodiscard]] const physics::PhysicsWorld& physics() const { return m_physics; }
    // The entity of each node of the level, in their order.
    [[nodiscard]] const std::vector<scene::Entity>& entities() const { return m_entities; }
    // Whether somebody walks, and who: nullptr where nobody can stand.
    [[nodiscard]] bool isWalking() const { return m_player.isValid(); }
    [[nodiscard]] const game::Character* character() const;
    [[nodiscard]] const game::FixedStepClock& clock() const { return m_clock; }
    // The CPU time of the last update.
    [[nodiscard]] f64 milliseconds() const { return m_milliseconds; }

private:
    void addBodies(const PlayDesc& desc);
    // With its feet there, looking where the camera looks.
    void addPlayer(const math::Vec3& feet);
    void step(const Controls& controls);

    physics::PhysicsWorld m_physics; // outlives the scene, whose bodies are in it
    scene::Scene m_scene;
    std::vector<scene::Entity> m_entities;
    scene::Entity m_player;
    math::Vec3 m_start{0.0f}; // where the feet of the player were at the beginning
    game::FixedStepClock m_clock;
    f64 m_milliseconds = 0.0;
};

} // namespace kay::editor
