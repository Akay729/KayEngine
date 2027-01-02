// SPDX-License-Identifier: MIT
#pragma once

// What the sandbox plays in a session: the objects that move, in the scene and in the playground of
// --scene physics. Who hosts moves them, as who is alone does; who is a guest sees them move, and asks the
// host for what it wants to do to them. Compiled into the tests too (tests/sandbox/).

#include <memory>
#include <vector>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/net/Session.h"
#include "kay/net/SharedEvents.h"
#include "kay/net/SharedTypes.h"
#include "kay/net/SharedWorld.h"
#include "kay/physics/PhysicsWorld.h"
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
// Where the player looks from, for what the host sends first.
struct LookFrom
{
    math::Vec3 position{0.0f};
};
KAY_DESCRIBED(ThrowBall);
KAY_DESCRIBED(ResetPlayground);
KAY_DESCRIBED(LookFrom);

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
    // playground begins again; the rest stays where it is.
    void end();

    // Every event of the session passes here.
    void take(const net::SessionEvent& event);
    // Once a frame, after the steps of the game and Scene::updateTransforms: what has to leave is given to
    // the session.
    void update(f64 seconds);

    // What this computer's player does: at once when it is the host, or alone.
    void throwBall(const math::Vec3& from, const math::Vec3& direction);
    void resetPlayground();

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
    [[nodiscard]] net::PlayerId localPlayer() const;

    scene::Scene* m_scene;
    physics::PhysicsWorld* m_physics;
    GameLoop* m_loop;
    PhysicsPlayground* m_playground;
    net::SharedTypes m_types;
    net::SharedEvents m_events;
    std::vector<Loaded> m_loaded;          // in the same order on every computer
    std::vector<scene::Entity> m_entities; // of m_loaded
    std::vector<scene::Entity> m_new;      // working memory of shareNew
    net::Session* m_session = nullptr;
    std::unique_ptr<net::WorldHost> m_host;
    std::unique_ptr<net::WorldGuest> m_guest;
    bool m_asLoaded = true;
    f64 m_toNextLook = 0.0;
};

} // namespace kay::sandbox
