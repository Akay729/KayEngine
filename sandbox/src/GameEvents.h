// SPDX-License-Identifier: MIT
#pragma once

// What there is to hear in the game: footsteps, landings and hits. game::ContactSounds plays them, and the
// section "Events" of the debug panel shows the last ones. Compiled into the tests too (tests/sandbox/).

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/physics/Surface.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::sandbox
{

struct GameEvent
{
    enum class Kind : u8
    {
        Footstep,
        Landing,
        Hit,
    };
    Kind kind = Kind::Footstep;
    std::array<scene::Entity, 2> entities;        // who walks, and nobody; or the two that have met
    std::array<physics::SurfaceId, 2> surfaces{}; // of the ground, and none; or of the two
    f32 strength = 0.0f;                          // m/s, of the walk or of the fall; or the N·s of the hit
};

class GameEvents
{
public:
    // How many it remembers.
    static constexpr u32 kCount = 8;

    // The surfaces have the names that `materials` give them.
    explicit GameEvents(std::span<const assets::Material> materials);

    // After each step of the game (game::stepPhysics). It allocates no memory.
    void collect(const scene::World& world, const physics::PhysicsWorld& physics);

    // Since the start.
    [[nodiscard]] u64 total() const { return m_total; }
    // The `i`-th from the last, which is 0; at most kCount of them, and as many as there have been.
    [[nodiscard]] const GameEvent& last(u32 i) const;
    // Such as "wood"; empty when nobody has said.
    [[nodiscard]] std::string_view nameOf(physics::SurfaceId surface) const;

    // The section "Events", in the current ImGui window. `world` has the names of the entities.
    void drawPanelSection(const scene::World& world) const;

private:
    void add(const GameEvent& event);

    std::vector<std::pair<physics::SurfaceId, std::string>> m_names;
    std::array<GameEvent, kCount> m_events; // the last one is at (m_total - 1) % kCount
    u64 m_total = 0;
};

} // namespace kay::sandbox
