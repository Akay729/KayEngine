// SPDX-License-Identifier: MIT
#include "kay/game/SoundEmitter.h"

#include <utility>

#include "kay/core/Profile.h"
#include "kay/game/Body.h"
#include "kay/scene/Entity.h"

namespace kay::game
{

SoundEmitter::~SoundEmitter()
{
    m_player->stop(m_instance);
}

SoundEmitter::SoundEmitter(SoundEmitter&& other) noexcept
    : m_player(other.m_player), m_event(other.m_event), m_offset(other.m_offset), m_volume(other.m_volume),
      m_started(other.m_started), m_instance(std::exchange(other.m_instance, {}))
{
}

SoundEmitter& SoundEmitter::operator=(SoundEmitter&& other) noexcept
{
    std::swap(m_player, other.m_player);
    std::swap(m_event, other.m_event);
    std::swap(m_offset, other.m_offset);
    std::swap(m_volume, other.m_volume);
    std::swap(m_started, other.m_started);
    std::swap(m_instance, other.m_instance);
    return *this;
}

void SoundEmitter::setVolume(f32 volume)
{
    m_volume = volume;
    m_player->setVolume(m_instance, volume);
}

void SoundEmitter::update(const math::Mat4& worldFromEntity)
{
    const math::Vec3 position(worldFromEntity * math::Vec4(m_offset, 1.0f));
    if (isPlaying())
    {
        m_player->setPosition(m_instance, position);
        return;
    }
    const audio::SoundEventDesc& event = m_player->event(m_event);
    // Of two that take the place of the oldest, each would stop the other at every frame.
    const bool startsAgain = event.loops && event.whenFull != audio::WhenFull::StopOldest;
    if (!m_started || startsAgain)
    {
        m_instance = m_player->play(m_event, {.position = position, .volume = m_volume});
        m_started = true;
    }
}

void updateSounds(scene::World& world, audio::SoundPlayer& player, const scene::Camera& listener)
{
    KAY_PROFILE_ZONE("Place sounds");
    player.setListener(listener.viewMatrix());
    world.each<SoundEmitter>([&world](scene::Entity entity, SoundEmitter& emitter)
                             { emitter.update(worldMatrix(world, entity)); });
}

} // namespace kay::game
