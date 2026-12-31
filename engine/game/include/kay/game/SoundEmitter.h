// SPDX-License-Identifier: MIT
// The bridge between scene and audio, which do not know each other (ARCHITECTURE.md §3): a component gives an
// entity a sound, and a system places all of them, and who listens, at each frame.
#pragma once

#include "kay/audio/SoundPlayer.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/World.h"

namespace kay::game
{

// The component of an entity that a sound comes from: a machine, a radio. The sound goes where the entity
// goes, and ends with the component, and so with the entity.
//
// Its event starts at the next updateSounds, and plays once, unless it loops. One that loops and had to give
// way to others (audio::SoundEventDesc::maxInstances) starts again when there is room, but for
// WhenFull::StopOldest: of many machines with the same event, `StopQuietest` leaves the nearest ones.
class SoundEmitter
{
public:
    // `event` is one of `player`, which must outlive the component and stay at its address. The sound comes
    // from `offset`, in the space of the entity.
    SoundEmitter(audio::SoundPlayer& player, audio::SoundEventId event, const math::Vec3& offset = {})
        : m_player(&player), m_event(event), m_offset(offset)
    {
    }
    ~SoundEmitter();
    SoundEmitter(SoundEmitter&& other) noexcept;
    SoundEmitter& operator=(SoundEmitter&& other) noexcept;
    SoundEmitter(const SoundEmitter&) = delete;
    SoundEmitter& operator=(const SoundEmitter&) = delete;

    [[nodiscard]] bool isPlaying() const { return m_player->isPlaying(m_instance); }
    // It multiplies the volume of the event (audio::SoundPlayDesc::volume).
    void setVolume(f32 volume);

private:
    friend void updateSounds(scene::World& world, audio::SoundPlayer& player, const scene::Camera& listener);

    void update(const math::Mat4& worldFromEntity);

    audio::SoundPlayer* m_player;
    audio::SoundEventId m_event;
    math::Vec3 m_offset;
    f32 m_volume = 1.0f;
    bool m_started = false;
    audio::SoundInstanceId m_instance;
};

// The system of the sounds, once a frame, before SoundPlayer::update: puts who listens where `listener` looks
// from, and each sound where its entity is as of the current step (worldMatrix). The emitters are those of
// `player`.
void updateSounds(scene::World& world, audio::SoundPlayer& player, const scene::Camera& listener);

} // namespace kay::game
