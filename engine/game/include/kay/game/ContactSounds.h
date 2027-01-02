// SPDX-License-Identifier: MIT
// What touches what, heard: the bridge between physics and audio, which do not know each other
// (ARCHITECTURE.md §3).
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "kay/audio/SoundPlayer.h"
#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/physics/Surface.h"
#include "kay/scene/World.h"

namespace kay::game
{

// Plays the footsteps of the characters and the hits of the bodies, with the events of their surfaces:
//
// - "Footstep.wood" for a foot on something whose surface is "wood", louder the faster it goes;
// - "Landing.wood" when it falls there, louder the longer the fall;
// - "Hit.wood" when a body hits something and one of the two is of wood, louder the harder the hit. Two
//   surfaces sound both, and twice the same only once.
//
// A surface without an event of its own has the one without a name, "Footstep", "Landing" or "Hit", and makes
// no sound without that either.
class ContactSounds
{
public:
    // Finds the events in `player`, which must outlive it and stay at its address: those that it has now.
    explicit ContactSounds(audio::SoundPlayer& player);

    // After each step of the game (stepPhysics). It allocates no memory.
    void play(const scene::World& world, const physics::PhysicsWorld& physics);

    enum class Kind : u8
    {
        Footstep,
        Landing,
        Hit,
    };
    // Something that the last step has made heard, for who tells other computers.
    struct Contact
    {
        Kind kind = Kind::Hit;
        std::array<physics::SurfaceId, 2> surfaces{}; // of the ground, and none; or of the two
        math::Vec3 position{0.0f};
        f32 strength = 0.0f; // m/s, of the walk or of the fall; or the N·s of the hit
        scene::Entity who;   // that walks
    };
    // Calls fn(const Contact&) for each of the last step.
    template <typename Fn>
    static void forEach(const scene::World& world, const physics::PhysicsWorld& physics, Fn&& fn)
    {
        world.each<const Character>(
            [&fn](scene::Entity entity, const Character& character)
            {
                if (const std::optional<Footstep>& step = character.footstep())
                {
                    fn(Contact{step->landing ? Kind::Landing : Kind::Footstep,
                               {step->surface, physics::SurfaceId::None},
                               step->position,
                               step->speed,
                               entity});
                }
            });
        for (const physics::Impact& impact : physics.impacts())
        {
            fn(Contact{
                Kind::Hit, {impact.surfaces[0], impact.surfaces[1]}, impact.position, impact.impulse, {}});
        }
    }
    void play(const Contact& contact);

    // How loud, from 0 to 1, a foot at `speed`, in m/s, a fall that ends at `speed`, and a hit of `impulse`,
    // in N·s.
    [[nodiscard]] static f32 footstepVolume(f32 speed);
    [[nodiscard]] static f32 landingVolume(f32 speed);
    [[nodiscard]] static f32 hitVolume(f32 impulse);

private:
    struct SurfaceEvent
    {
        physics::SurfaceId surface = physics::SurfaceId::None; // None for the event of all the others
        audio::SoundEventId event{};
    };
    static constexpr usize kKindCount = 3;

    [[nodiscard]] std::optional<audio::SoundEventId> find(Kind kind, physics::SurfaceId surface) const;
    void play(std::optional<audio::SoundEventId> event, const math::Vec3& position, f32 volume);

    audio::SoundPlayer* m_player;
    std::array<std::vector<SurfaceEvent>, kKindCount> m_events; // by kind
};

} // namespace kay::game
