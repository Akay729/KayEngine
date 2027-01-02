// SPDX-License-Identifier: MIT
#pragma once

// The part of the sandbox that is a game: what moves in the scene, in fixed steps (game::FixedStepClock), and
// the section "Game" of the debug panel, which stops the time and slows it down. Compiled into the tests too
// (tests/sandbox/).

#include "kay/core/Types.h"
#include "kay/game/ContactSounds.h"
#include "kay/game/FixedStepClock.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

// The largest value of --spin, in degrees per second: ten turns.
inline constexpr f32 kMaxSpin = 3600.0f;

// The component of an object that turns on itself (--spin), around the vertical through the middle of its
// box. Center, axis and pose are relative to the parent of the entity.
struct Spin
{
    math::Pose start;
    math::Vec3 center{0.0f};
    math::Vec3 axis{0.0f, 1.0f, 0.0f};
    f32 radiansPerSecond = 0.0f; // positive turns left, seen from above
    f32 angle = 0.0f;            // since the start, within [-pi, pi]
};

class GameEvents;
class Player;

// Runs the fixed steps of each frame and places what they move. The free camera is not part of the game: it
// flies around it on its own (game::FlyCamera).
class GameLoop
{
public:
    // Registers the components of the game in the world of `scene`. The scene, `time`, which the variables of
    // the engine change too (game::registerCVars), and `physics`, where the bodies of the scene are
    // (game::Body), must outlive the loop; without `physics` nothing is solid.
    GameLoop(scene::Scene& scene, game::TimeControl& time, physics::PhysicsWorld* physics = nullptr);

    // Who walks (Player::step), which must live until the last update; nobody without it.
    void setPlayer(Player* player) { m_player = player; }
    // Who hears what each step makes (GameEvents::collect), until the last update; nobody without it.
    void setEvents(GameEvents* events) { m_events = events; }
    // What plays them (game::ContactSounds::play), until the last update; silence without it.
    void setSounds(game::ContactSounds* sounds) { m_sounds = sounds; }

    // On a guest of a session: what moves is what the host moves (game::followHost), and only the player and
    // the physics of this computer go on.
    void setFollowsHost(bool follows) { m_followsHost = follows; }

    // --spin: every mesh that the scene has now begins to turn on itself. The transforms must be up to date
    // (Scene::updateTransforms).
    void spinMeshes(f32 degreesPerSecond);

    // Once per frame, before Scene::updateTransforms: runs the steps due `frameNanoseconds` after the last
    // call, then puts what they move between the last two (game::interpolateMotion).
    void update(u64 frameNanoseconds);

    [[nodiscard]] const game::FixedStepClock& clock() const { return m_clock; }
    // The CPU time of the last update.
    [[nodiscard]] f64 milliseconds() const { return m_milliseconds; }
    // Its part for the physics (game::stepPhysics), and the mean of a step over about a second, for the
    // panel.
    [[nodiscard]] f64 physicsMilliseconds() const { return m_physicsMilliseconds; }
    [[nodiscard]] f64 shownPhysicsMilliseconds() const;

    // The section "Game", in the current ImGui window.
    void drawPanelSection();

private:
    // Averages over about a second of real time: from a frame to the next the figures change too quickly to
    // be read.
    struct Averages
    {
        u64 nanoseconds = 0;
        u64 steps = 0;
        u32 frames = 0;
        f64 milliseconds = 0.0;
        f64 physicsMilliseconds = 0.0;
    };

    // The systems, in order.
    void step();

    scene::Scene* m_scene;
    game::TimeControl* m_time;
    physics::PhysicsWorld* m_physics;
    Player* m_player = nullptr;
    GameEvents* m_events = nullptr;
    game::ContactSounds* m_sounds = nullptr;
    bool m_followsHost = false;
    game::FixedStepClock m_clock;
    f64 m_milliseconds = 0.0;
    f64 m_physicsMilliseconds = 0.0;
    Averages m_measuring;
    Averages m_shown;
};

} // namespace kay::sandbox
