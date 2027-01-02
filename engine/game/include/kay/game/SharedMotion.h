// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/net/SharedTypes.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/World.h"

namespace kay::game
{

// The movement of the entities in a session (kay/net/SharedWorld.h). On the host it is made as always, by the
// systems of the game and by the physics. On a guest it arrives: no system moves there what is shared, and
// the bodies of those entities, whatever they are, go where the host's have gone.
//
//     net::SharedTypes types;
//     game::shareMotion(types); // on every computer
//     // on a guest, when a state of the world arrives:
//     if (guest.take(event) && guest.takenMoment()) { clock.arrived(*guest.takenMoment()); }
//     // and in each fixed step, after beginStep and in place of the systems that move what is shared:
//     clock.step();
//     game::followHost(world, physics, clock.shown()); // HostClock.h
//     // on a guest, once its session is over and it decides again:
//     game::stopFollowing(world);

// What travels of a Motion: where it is after the last step of the host, to the millimeter.
struct MotionState
{
    math::Vec3 position{0.0f};
    math::Quat rotation = glm::identity<math::Quat>();
    math::Vec3 scale{1.0f};
    u8 jumps = 0; // Motion::jumps: it has changed when the entity did not go there, but is there

    [[nodiscard]] math::Pose pose() const { return {position, rotation, scale}; }
};
KAY_DESCRIBED(MotionState);

// The component of an entity of a guest whose movement comes from the host: the last states that have
// arrived.
class ReceivedMotion
{
public:
    // `moment` is when it was so, in steps of the host's game: later than those before.
    void add(u32 moment, const MotionState& state);
    // Where it was at that moment, between two states. After the last one it is still there: nothing goes on
    // by itself.
    [[nodiscard]] MotionState at(f64 moment) const;

    // The jumps of the last state that followHost has shown; none before the first.
    std::optional<u8> shownJumps;

private:
    struct State
    {
        u32 moment = 0;
        MotionState state;
    };
    static constexpr usize kStates = 12; // of 30 a second: what it takes with 300 ms of irregularity
    std::array<State, kStates> m_states; // the oldest first
    usize m_count = 0;
};

// Shares Motion, for the entities that have one. On a guest one that the host has made gets a Motion and a
// Transform with it.
void shareMotion(net::SharedTypes& types);

// The system of a guest's step: everything goes where the host had it at `moment` (HostClock::shown). The
// characters of this computer's players go by themselves (SessionCharacters).
void followHost(scene::World& world, physics::PhysicsWorld& physics, f64 moment);

// From now on this computer moves them, from where they are: the bodies are again what they were.
void stopFollowing(scene::World& world);

} // namespace kay::game
