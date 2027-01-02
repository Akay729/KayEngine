// SPDX-License-Identifier: MIT
#include "kay/game/SharedMotion.h"

#include <optional>
#include <utility>

#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/Motion.h"
#include "kay/math/Reflection.h"
#include "kay/scene/CommandBuffer.h"
#include "kay/scene/Components.h"

namespace kay::game
{

KAY_REFLECT(MotionState, "game.MotionState", 1, KAY_FIELD(position, .unit = "m", .step = 0.001),
            KAY_FIELD(rotation), KAY_FIELD(scale, .step = 0.001), KAY_FIELD(jumps, .min = 0, .max = 255))

void shareMotion(net::SharedTypes& types)
{
    types.add<Motion, MotionState>(
        [](const scene::World&, scene::Entity, const Motion& motion)
        {
            const math::Pose& pose = motion.current();
            return std::optional(MotionState{pose.position, pose.rotation, pose.scale, motion.jumps()});
        },
        [](scene::World& world, scene::Entity entity, const MotionState& state)
        {
            if (ReceivedMotion* const there = world.get<ReceivedMotion>(entity))
            {
                there->state = state;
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
            // Not where it was before the host has said anything: the first step puts it there.
            world.add(entity, ReceivedMotion{.state = state, .jumps = static_cast<u8>(state.jumps + 1)});
        });
}

void followHost(scene::World& world, physics::PhysicsWorld& physics)
{
    KAY_PROFILE_ZONE("Follow the host");
    world.each<Body, const net::Shared>([](Body& body, const net::Shared&) { body.setLed(true); });
    world.each<ReceivedMotion, Motion>(
        [&](scene::Entity entity, ReceivedMotion& received, Motion& motion)
        {
            if (std::exchange(received.jumps, received.state.jumps) != received.state.jumps)
            {
                teleport(world, physics, entity, received.state.pose());
                return;
            }
            motion.move(received.state.pose());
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
