// SPDX-License-Identifier: MIT
// How the character of a player moves in a session, whose host decides and is some time away. The guest does
// not wait for it: its character does at once what it is asked, in a world that is that of some time ago, and
// sends the host the same inputs, one for each step. The host does them one by one, and answers where that
// has brought the character: when it is elsewhere, the guest starts again from there and does once more the
// inputs that the host has still to do.
//
// Who uses a session wants game::SessionCharacters, which carries all this; these are its parts.
#pragma once

#include <cstddef>
#include <vector>

#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/math/Math.h"
#include "kay/net/BitStream.h"
#include "kay/net/SharedTypes.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::game
{

// What a character stands on, when it is something that moves: a guest sees it where it was some time ago,
// and its character is in the right place when it is in the right place on that.
struct Footing
{
    net::SharedId ground;      // none: what does not move, or nothing
    math::Vec3 position{0.0f}; // of the ground
};
KAY_DESCRIBED(Footing);
[[nodiscard]] Footing footingOf(const scene::World& world, const Character& character);

// What the host says of the character of a guest: after which of its inputs, and how it is then.
struct CharacterAnswer
{
    u32 step = 0;
    CharacterState state;
    Footing footing;
};
KAY_DESCRIBED(CharacterAnswer);

// On the guest, for its own character.
class CharacterPrediction
{
public:
    struct Statistics
    {
        u32 corrections = 0;     // since the start
        f32 lastError = 0.0f;    // meters, of the last answer
        u32 waiting = 0;         // inputs that the host has not answered yet
        f32 milliseconds = 0.0f; // of the last correction
    };

    // For another character of the same player: nothing is left of the one before, but the numbers go on.
    void restart();
    // Before the step of the game: `input` is what the player asks now. The character is given what the host
    // will read of it.
    void beginStep(Character& character, const CharacterInput& input);
    // After it (stepPhysics).
    void endStep(const scene::World& world, const Character& character);

    // The inputs without an answer, for the host. Each message has all of them, up to kSentInputs: one that
    // is lost takes nothing away.
    void write(net::BitWriter& writer) const;
    static constexpr u32 kSentInputs = 32;

    // The answer of the host: puts the character right, when it must. `entity` has it, in `world`.
    void take(const CharacterAnswer& answer, scene::World& world, const physics::PhysicsWorld& physics,
              scene::Entity entity);

    // To be added to where the character is shown: what is left of the last corrections, which are spread
    // over about a tenth of a second. endStep makes it smaller.
    [[nodiscard]] const math::Vec3& offset() const { return m_offset; }
    [[nodiscard]] const Statistics& statistics() const { return m_statistics; }

private:
    struct Done
    {
        u32 step = 0;
        CharacterInput input;
        math::Vec3 position{0.0f}; // after it
        Footing footing;
    };

    u32 m_step = 0; // of the last input
    std::vector<Done> m_done;
    std::vector<std::byte> m_bytes;
    math::Vec3 m_offset{0.0f};
    Statistics m_statistics;
};

// On the host, for the character of a guest.
class CharacterCommands
{
public:
    // A message of CharacterPrediction::write. false when it is not one.
    bool read(net::BitReader& reader);

    // Before each step of the game: gives the character what it has to do in it. One input for each step;
    // none when it has not arrived in time, and the character waits; two when they have piled up.
    void beginStep(Character& character);
    // After it: the answer to send.
    [[nodiscard]] CharacterAnswer answer(const scene::World& world, const Character& character) const;

    [[nodiscard]] u32 waiting() const { return static_cast<u32>(m_inputs.size()); }

private:
    struct Input
    {
        u32 step = 0;
        CharacterInput input;
    };

    std::vector<Input> m_inputs; // in order, all after m_done
    u32 m_done = 0;
    // The fewest that have been waiting in the last second: as many could be done at once without ever being
    // short of them.
    u32 m_fewest = 0;
    u32 m_fewestNow = 0;
    u32 m_steps = 0;
    // How many more than one for each step it can still do: who sends too many does not run faster.
    f32 m_credit = 0.0f;
};

} // namespace kay::game
