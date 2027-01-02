// SPDX-License-Identifier: MIT
#include "kay/game/Motion.h"

#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/SessionCharacters.h"
#include "kay/game/SharedMotion.h"
#include "kay/game/SoundEmitter.h"
#include "kay/scene/Components.h"

namespace kay::game
{

void registerComponents(scene::World& world)
{
    world.registerComponent<Motion>("Motion");
    world.registerComponent<Body>("Body");
    world.registerComponent<Character>("Character");
    world.registerComponent<SoundEmitter>("SoundEmitter");
    world.registerComponent<ReceivedMotion>("ReceivedMotion");
    world.registerComponent<PlayerCharacter>("PlayerCharacter");
    world.registerComponent<FollowedCharacter>("FollowedCharacter");
}

void beginStep(scene::World& world)
{
    KAY_PROFILE_ZONE("Begin step");
    world.each<Motion>([](Motion& motion) { motion.m_previous = motion.m_current; });
}

void interpolateMotion(scene::World& world, f32 alpha)
{
    KAY_PROFILE_ZONE("Interpolate motion");
    world.each<Motion, scene::Transform>(
        [alpha](Motion& motion, scene::Transform& transform)
        {
            if (motion.m_previous == motion.m_current)
            {
                if (!motion.m_settled)
                {
                    transform.set(motion.m_current.matrix());
                    motion.m_settled = true;
                }
                return;
            }
            transform.set(math::interpolate(motion.m_previous, motion.m_current, alpha).matrix());
            motion.m_settled = false;
        });
}

} // namespace kay::game
