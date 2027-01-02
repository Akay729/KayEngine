// SPDX-License-Identifier: MIT
#pragma once

// What the sandbox plays in a session: the objects that move, in the scene and in the playground of
// --scene physics. Who hosts moves them, as who is alone does; who is a guest sees them move, and asks the
// host for what it wants to do to them. Compiled into the tests too (tests/sandbox/).

#include <memory>
#include <optional>
#include <vector>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/game/ContactSounds.h"
#include "kay/game/HostClock.h"
#include "kay/game/SessionCharacters.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/net/Session.h"
#include "kay/net/SharedEvents.h"
#include "kay/net/SharedTypes.h"
#include "kay/net/SharedWorld.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Entity.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

class GameLoop;
class PhysicsPlayground;

// The commands of a player: see PhysicsPlayground.
struct ThrowBall
{
    math::Vec3 from{0.0f};
    math::Vec3 direction{0.0f, 0.0f, -1.0f};
};
struct ResetPlayground
{
};
// A character for the player, on the floor under `from`, in place of the one it may have; or none.
struct Walk
{
    math::Vec3 from{0.0f};
    f32 yaw = 0.0f; // as scene::Camera::yaw
};
struct StopWalking
{
};
// An event: something has been heard, in that step of the host's game (game::ContactSounds).
struct Heard
{
    u32 moment = 0;
    u32 kind = 0;
    u32 surface = 0;
    u32 otherSurface = 0;
    math::Vec3 position{0.0f};
    f32 strength = 0.0f;
    u32 player = 0; // who walks: it has heard it already
};
// Where the player looks from, for what the host sends first.
struct LookFrom
{
    math::Vec3 position{0.0f};
};
KAY_DESCRIBED(ThrowBall);
KAY_DESCRIBED(ResetPlayground);
KAY_DESCRIBED(LookFrom);
KAY_DESCRIBED(Walk);
KAY_DESCRIBED(StopWalking);
KAY_DESCRIBED(Heard);

class SharedGame
{
public:
    // Once the scene is as every computer loads it, and nothing has moved yet: what has a game::Motion, or a
    // body that the physics moves, is shared. All must outlive this object; there is no playground in most
    // scenes.
    SharedGame(scene::Scene& scene, physics::PhysicsWorld& physics, GameLoop& loop,
               PhysicsPlayground* playground);
    ~SharedGame();
    SharedGame(const SharedGame&) = delete;
    SharedGame& operator=(const SharedGame&) = delete;

    // Of all that must be the same to play together, for net::SessionDesc::contentHash with that of the
    // scene.
    [[nodiscard]] u64 hash() const;

    // This computer hosts `session`, or has just entered it. It must outlive this, or end() come first.
    // What a guest had moved goes back to where it was loaded, and what the host has comes in its place.
    void begin(net::Session& session);
    // Alone, without a session. After one of somebody else, what it has brought goes away, and the
    // playground begins again; the rest stays where it is, and who walks goes on.
    void end();

    // Every event of the session passes here.
    void take(const net::SessionEvent& event);
    // Once a frame, after the steps of the game and Scene::updateTransforms: what has to leave is given to
    // the session.
    void update(f64 seconds);

    // What this computer's player does: at once when it is the host, or alone.
    void throwBall(const math::Vec3& from, const math::Vec3& direction);
    void resetPlayground();

    // Somebody walks in place of the camera. false, after logging why, when nobody can stand there; on a
    // guest the host says so, and its character comes some time after.
    bool walk(const scene::Camera& camera);
    void stopWalking();
    // Of this computer's player: invalid while the camera is free.
    [[nodiscard]] scene::Entity character() const;
    // What it is asked in the next step, and how characters move: that is of everybody, and up to the host.
    void setInput(const game::CharacterInput& input, const game::CharacterMovement& movement);
    // How far from its entity it must be shown (game::SessionCharacters::offset).
    [[nodiscard]] math::Vec3 characterOffset() const;
    [[nodiscard]] const game::CharacterDesc& characterDesc() const { return m_characterDesc; }

    // Of each step of the GameLoop, before the systems that move something: true when the host moves
    // everything, and they have nothing to do. endStep comes after the physics.
    bool beginStep();
    void endStep();
    // What plays what is heard elsewhere, until the last step; silence without it.
    void setSounds(game::ContactSounds* sounds) { m_sounds = sounds; }

    // The place of a player in the session, from 0, for its color.
    [[nodiscard]] u32 slotOf(net::PlayerId player) const;

    [[nodiscard]] PhysicsPlayground* playground() const { return m_playground; }
    [[nodiscard]] const net::WorldHost* host() const { return m_host.get(); }
    [[nodiscard]] const net::WorldGuest* guest() const { return m_guest.get(); }

    // Its lines of the section "Network", in the current ImGui window.
    void drawPanelLines() const;

private:
    struct Loaded
    {
        scene::Entity entity;
        math::Pose place;
    };

    void shareNew();
    bool create(net::PlayerId player, const math::Vec3& from, f32 yaw);
    void destroyCharacter(net::PlayerId player);
    void destroyCharacters();
    void respawnFallen();
    void tellContacts();
    // This computer's player is this one from now on, and so is who walks for it.
    void setLocalPlayer(net::PlayerId player);
    // Where its character is, to have another one there; nothing when nobody walks.
    [[nodiscard]] std::optional<Walk> ownPlace() const;

    scene::Scene* m_scene;
    physics::PhysicsWorld* m_physics;
    GameLoop* m_loop;
    PhysicsPlayground* m_playground;
    net::SharedTypes m_types;
    net::SharedEvents m_events;
    game::CharacterDesc m_characterDesc;
    game::SessionCharacters m_characters;
    game::HostClock m_clock;
    game::ContactSounds* m_sounds = nullptr;
    struct Start // of a character, for when it falls out of the scene
    {
        net::PlayerId player = net::PlayerId::None;
        math::Vec3 feet{0.0f};
        f32 yaw = 0.0f;
    };
    std::vector<Start> m_starts;
    std::vector<Heard> m_heard;        // on a guest, not shown yet
    std::vector<scene::Entity> m_gone; // working memory of destroyCharacters
    u32 m_step = 0;
    std::vector<Loaded> m_loaded;          // in the same order on every computer
    std::vector<scene::Entity> m_entities; // of m_loaded
    std::vector<scene::Entity> m_new;      // working memory of shareNew
    net::Session* m_session = nullptr;
    net::PlayerId m_localPlayer = net::PlayerId::None; // a session that has ended does not know it any more
    std::unique_ptr<net::WorldHost> m_host;
    std::unique_ptr<net::WorldGuest> m_guest;
    bool m_asLoaded = true;
    f64 m_toNextLook = 0.0;
};

} // namespace kay::sandbox
