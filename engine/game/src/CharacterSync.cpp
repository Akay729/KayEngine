// SPDX-License-Identifier: MIT
#include "kay/game/CharacterSync.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/math/Reflection.h"
#include "kay/net/ValueCodec.h"

namespace kay::game
{

KAY_REFLECT(Footing, "game.Footing", 1, KAY_FIELD(ground), KAY_FIELD(position))
KAY_REFLECT(CharacterAnswer, "game.CharacterAnswer", 1, KAY_FIELD(step), KAY_FIELD(state), KAY_FIELD(footing))

namespace
{

// The two ends compute the same, but for the last bits of a number: what is less than this is no difference.
constexpr f32 kTolerance = 0.01f; // meters
// Farther than this it has been put elsewhere: nobody wants to see it slide there.
constexpr f32 kLongestSlide = 2.0f;
constexpr f32 kSlideSeconds = 0.1f;
// The inputs that are remembered, for a host that does not answer: after it they are worth nothing.
constexpr usize kMaxDone = 2 * usize{kStepsPerSecond};

constexpr u32 kMaxWaiting = kStepsPerSecond;
constexpr f32 kMaxCredit = 0.5f * static_cast<f32>(kStepsPerSecond);

[[nodiscard]] bool isSame(const CharacterInput& a, const CharacterInput& b)
{
    return a.move == b.move && a.yaw == b.yaw && a.faceForward == b.faceForward && a.run == b.run &&
           a.crouch == b.crouch && a.jump == b.jump;
}

// As the host will have it: the numbers that travel have fewer bits.
[[nodiscard]] CharacterInput asSent(const CharacterInput& input, std::vector<std::byte>& bytes)
{
    net::BitWriter writer(bytes);
    net::writeValue(writer, input);
    net::BitReader reader(writer.finish());
    CharacterInput sent;
    net::readValue(reader, sent);
    return sent;
}

} // namespace

Footing footingOf(const scene::World& world, const Character& character)
{
    const physics::Ground ground = character.body().ground();
    if (ground.state != physics::Ground::State::Walkable)
    {
        return {};
    }
    const scene::Entity entity = entityOf(ground.userData);
    const auto* const shared = world.isAlive(entity) ? world.get<net::Shared>(entity) : nullptr;
    const auto* const motion = shared != nullptr ? world.get<Motion>(entity) : nullptr;
    return motion != nullptr ? Footing{shared->id, motion->current().position} : Footing{};
}

void CharacterPrediction::restart()
{
    m_done.clear();
    m_offset = math::Vec3(0.0f);
}

void CharacterPrediction::beginStep(Character& character, const CharacterInput& input)
{
    Done done;
    done.step = ++m_step;
    done.input = asSent(input, m_bytes);
    character.setInput(done.input);
    m_done.push_back(done);
    if (m_done.size() > kMaxDone)
    {
        m_done.erase(m_done.begin());
    }
}

void CharacterPrediction::endStep(const scene::World& world, const Character& character)
{
    KAY_ASSERT_MSG(!m_done.empty(), "endStep comes after beginStep");
    m_done.back().position = character.body().position();
    m_done.back().footing = footingOf(world, character);
    m_offset *= std::exp(-kStepSeconds / kSlideSeconds * 3.0f);
    m_statistics.waiting = static_cast<u32>(m_done.size());
}

void CharacterPrediction::write(net::BitWriter& writer) const
{
    const usize count = std::min<usize>(m_done.size(), kSentInputs);
    const usize first = m_done.size() - count;
    writer.number(count);
    if (count == 0)
    {
        return;
    }
    writer.bits(m_done[first].step, 32);
    for (usize i = first; i < m_done.size(); ++i)
    {
        // Most are as the one before.
        const bool same = i > first && isSame(m_done[i].input, m_done[i - 1].input);
        writer.boolean(same);
        if (!same)
        {
            net::writeValue(writer, m_done[i].input);
        }
    }
}

void CharacterPrediction::take(const CharacterAnswer& answer, scene::World& world,
                               const physics::PhysicsWorld& physics, scene::Entity entity)
{
    // An answer older than one that has come already has nothing to compare with.
    const auto found = std::ranges::find(m_done, answer.step, &Done::step);
    if (found == m_done.end())
    {
        return;
    }
    // On the same ground, how it is on it.
    const bool sameGround = answer.footing.ground.isValid() && answer.footing.ground == found->footing.ground;
    const math::Vec3 way = sameGround ? found->footing.position - answer.footing.position : math::Vec3(0.0f);
    CharacterState state = answer.state;
    state.position += way;
    m_statistics.lastError = glm::distance(found->position, state.position);
    m_done.erase(m_done.begin(), found + 1);
    m_statistics.waiting = static_cast<u32>(m_done.size());
    if (m_statistics.lastError <= kTolerance)
    {
        return;
    }
    KAY_PROFILE_ZONE("Correct the character");
    const Stopwatch stopwatch;
    Character& character = *world.get<Character>(entity);
    Motion& motion = *world.get<Motion>(entity);
    const math::Vec3 shown = character.body().position() + m_offset;
    character.restore(state, motion);
    for (Done& done : m_done)
    {
        motion.place(motion.current()); // the frames show the last of these steps, not the whole way
        character.simulate(motion, done.input, std::max(-physics.gravity().y, 0.0f));
        done.position = character.body().position();
        done.footing = footingOf(world, character);
    }
    m_offset = shown - character.body().position();
    if (glm::length(m_offset) > kLongestSlide)
    {
        m_offset = math::Vec3(0.0f);
    }
    m_statistics.corrections += 1;
    m_statistics.milliseconds = static_cast<f32>(stopwatch.elapsedMilliseconds());
}

bool CharacterCommands::read(net::BitReader& reader)
{
    const u64 count = reader.number();
    if (count > CharacterPrediction::kSentInputs)
    {
        return false;
    }
    u32 step = count > 0 ? static_cast<u32>(reader.bits(32)) : 0;
    CharacterInput input;
    for (u64 i = 0; i < count; ++i, ++step)
    {
        if (!reader.boolean())
        {
            net::readValue(reader, input);
        }
        else if (i == 0)
        {
            return false;
        }
        if (reader.hasFailed())
        {
            return false;
        }
        const u32 last = m_inputs.empty() ? m_done : m_inputs.back().step;
        // A hole stays when the guest has not been heard for longer than it remembers.
        if (step > last && m_inputs.size() < kMaxWaiting)
        {
            m_inputs.push_back({.step = step, .input = input});
        }
    }
    return true;
}

void CharacterCommands::beginStep(Character& character)
{
    m_credit = std::min(m_credit + 1.0f, kMaxCredit);
    m_fewestNow = std::min(m_fewestNow, waiting());
    if (++m_steps >= kStepsPerSecond)
    {
        m_steps = 0;
        m_fewest = m_fewestNow;
        m_fewestNow = waiting();
    }
    usize count = 1;
    if (m_fewest > 1)
    {
        count = 2; // one more than needed, until the fewest is one
        m_fewest -= 1;
    }
    if (m_inputs.size() > kStepsPerSecond / 4)
    {
        count = 3; // after a hole in the network
    }
    count = std::min({count, m_inputs.size(), static_cast<usize>(m_credit), Character::kMaxInputs});
    std::array<CharacterInput, Character::kMaxInputs> inputs;
    for (usize i = 0; i < count; ++i)
    {
        inputs[i] = m_inputs[i].input;
        m_done = m_inputs[i].step;
    }
    m_inputs.erase(m_inputs.begin(), m_inputs.begin() + static_cast<std::ptrdiff_t>(count));
    m_credit -= static_cast<f32>(count);
    character.setInputs(std::span(inputs).first(count));
}

CharacterAnswer CharacterCommands::answer(const scene::World& world, const Character& character) const
{
    return {.step = m_done, .state = character.state(), .footing = footingOf(world, character)};
}

} // namespace kay::game
