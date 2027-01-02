// SPDX-License-Identifier: MIT
#include "kay/game/SharedMotion.h"

#include <algorithm>
#include <optional>
#include <span>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/Motion.h"
#include "kay/math/Reflection.h"
#include "kay/scene/CommandBuffer.h"
#include "kay/scene/Components.h"

namespace kay::game
{

KAY_REFLECT(MotionState, "game.MotionState", 1, KAY_FIELD(position, .unit = "m", .step = 0.001),
            KAY_FIELD(rotation), KAY_FIELD(scale, .step = 0.001), KAY_FIELD(jumps, .min = 0, .max = 255))

namespace
{

// Of WorldHost, in steps: what has changed in a state had not changed in the one before.
constexpr u32 kStepsBetweenStates = 2;

} // namespace

void ReceivedMotion::add(u32 moment, const MotionState& state)
{
    const auto push = [this](u32 when, const MotionState& what)
    {
        if (m_count == kStates)
        {
            std::ranges::move(std::span(m_states).subspan(1), m_states.begin());
            --m_count;
        }
        m_states[m_count++] = {when, what};
    };
    if (m_count > 0)
    {
        const State last = m_states[m_count - 1];
        if (moment <= last.moment)
        {
            m_states[m_count - 1].state = state;
            return;
        }
        // It stood still until just before, or the host would have said so; for a state or two that are
        // missing the network has lost them, and it was on its way.
        if (moment - last.moment > 3 * kStepsBetweenStates)
        {
            push(moment - kStepsBetweenStates, last.state);
        }
    }
    push(moment, state);
}

MotionState ReceivedMotion::at(f64 moment) const
{
    KAY_ASSERT(m_count > 0);
    usize next = 0;
    while (next < m_count && static_cast<f64>(m_states[next].moment) <= moment)
    {
        ++next;
    }
    if (next == 0 || next == m_count)
    {
        return m_states[next == 0 ? 0 : m_count - 1].state;
    }
    const State& from = m_states[next - 1];
    const State& to = m_states[next];
    if (from.state.jumps != to.state.jumps)
    {
        return from.state; // there is no way between the two
    }
    const f64 alpha = (moment - static_cast<f64>(from.moment)) / static_cast<f64>(to.moment - from.moment);
    const math::Pose pose = math::interpolate(from.state.pose(), to.state.pose(), static_cast<f32>(alpha));
    return {pose.position, pose.rotation, pose.scale, from.state.jumps};
}

void shareMotion(net::SharedTypes& types)
{
    types.add<Motion, MotionState>(
        [](const scene::World&, scene::Entity, const Motion& motion)
        {
            const math::Pose& pose = motion.current();
            return std::optional(MotionState{pose.position, pose.rotation, pose.scale, motion.jumps()});
        },
        [&types](scene::World& world, scene::Entity entity, const MotionState& state)
        {
            if (ReceivedMotion* const there = world.get<ReceivedMotion>(entity))
            {
                there->add(types.moment(), state);
                return;
            }
            if (!world.has<Motion>(entity))
            {
                world.add(entity, Motion(state.pose()));
            }
            if (!world.has<scene::Transform>(entity))
            {
                world.add(entity, scene::Transform(state.pose().matrix()));
            }
            ReceivedMotion received;
            received.add(types.moment(), state);
            world.add(entity, received);
        });
}

void followHost(scene::World& world, physics::PhysicsWorld& physics, f64 moment)
{
    KAY_PROFILE_ZONE("Follow the host");
    world.each<Body, const net::Shared>([](Body& body, const net::Shared&) { body.setLed(true); });
    world.each<ReceivedMotion, Motion>(
        [&](scene::Entity entity, ReceivedMotion& received, Motion& motion)
        {
            if (world.has<Character>(entity))
            {
                return;
            }
            const MotionState now = received.at(moment);
            // The first time too: where it was before, the host has not said.
            if (std::exchange(received.shownJumps, now.jumps) != now.jumps)
            {
                teleport(world, physics, entity, now.pose());
                return;
            }
            motion.move(now.pose());
        });
}

void stopFollowing(scene::World& world)
{
    world.each<Body>([](Body& body) { body.setLed(false); });
    scene::CommandBuffer commands(world);
    world.each<const ReceivedMotion>([&commands](scene::Entity entity, const ReceivedMotion&)
                                     { commands.remove<ReceivedMotion>(entity); });
    commands.apply();
}

} // namespace kay::game
