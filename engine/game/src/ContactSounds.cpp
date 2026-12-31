// SPDX-License-Identifier: MIT
#include "kay/game/ContactSounds.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "kay/core/Profile.h"
#include "kay/game/Character.h"
#include "kay/scene/Entity.h"

namespace kay::game
{
namespace
{

// The events of each kind, up to the name of the surface.
constexpr std::array<std::string_view, 3> kPrefixes{"Footstep", "Landing", "Hit"};

// What is as loud as it gets: who runs (CharacterMovement::runSpeed), a fall from 2 m, and a chair of 7 kg
// that falls from its height.
constexpr f32 kLoudFootstep = 5.5f; // m/s
constexpr f32 kLoudLanding = 6.0f;  // m/s
constexpr f32 kLoudHit = 20.0f;     // N·s

} // namespace

ContactSounds::ContactSounds(audio::SoundPlayer& player) : m_player(&player)
{
    static_assert(kPrefixes.size() == kKindCount);
    for (u32 i = 0; i < player.eventCount(); ++i)
    {
        const audio::SoundEventId id{i};
        const std::string_view name = player.event(id).name;
        for (usize kind = 0; kind < kKindCount; ++kind)
        {
            const std::string_view prefix = kPrefixes[kind];
            if (name == prefix)
            {
                m_events[kind].push_back({physics::SurfaceId::None, id});
            }
            else if (name.size() > prefix.size() + 1 && name.starts_with(prefix) &&
                     name[prefix.size()] == '.')
            {
                m_events[kind].push_back({physics::surfaceId(name.substr(prefix.size() + 1)), id});
            }
        }
    }
}

void ContactSounds::play(const scene::World& world, const physics::PhysicsWorld& physics)
{
    KAY_PROFILE_ZONE("Contact sounds");
    world.each<const Character>(
        [this](const Character& character)
        {
            if (const std::optional<Footstep>& step = character.footstep())
            {
                play(find(step->landing ? Kind::Landing : Kind::Footstep, step->surface), step->position,
                     step->landing ? landingVolume(step->speed) : footstepVolume(step->speed));
            }
        });
    for (const physics::Impact& impact : physics.impacts())
    {
        const std::optional<audio::SoundEventId> first = find(Kind::Hit, impact.surfaces[0]);
        const std::optional<audio::SoundEventId> second = find(Kind::Hit, impact.surfaces[1]);
        const f32 volume = hitVolume(impact.impulse);
        play(first, impact.position, volume);
        if (second != first)
        {
            play(second, impact.position, volume);
        }
    }
}

f32 ContactSounds::footstepVolume(f32 speed)
{
    return std::clamp(speed / kLoudFootstep, 0.0f, 1.0f);
}

f32 ContactSounds::landingVolume(f32 speed)
{
    return std::clamp(speed / kLoudLanding, 0.0f, 1.0f);
}

f32 ContactSounds::hitVolume(f32 impulse)
{
    // The root: between a book and a crate there is a hundred times as much, and both must be heard.
    return std::sqrt(std::clamp(impulse / kLoudHit, 0.0f, 1.0f));
}

std::optional<audio::SoundEventId> ContactSounds::find(Kind kind, physics::SurfaceId surface) const
{
    const std::vector<SurfaceEvent>& events = m_events[static_cast<usize>(kind)];
    auto found = std::ranges::find(events, surface, &SurfaceEvent::surface);
    if (found == events.end())
    {
        found = std::ranges::find(events, physics::SurfaceId::None, &SurfaceEvent::surface);
    }
    return found != events.end() ? std::optional(found->event) : std::nullopt;
}

void ContactSounds::play(std::optional<audio::SoundEventId> event, const math::Vec3& position, f32 volume)
{
    if (event)
    {
        m_player->play(*event, {.position = position, .volume = volume});
    }
}

} // namespace kay::game
