// SPDX-License-Identifier: MIT
#include "SceneSounds.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

#include "kay/game/SoundEmitter.h"
#include "kay/math/Math.h"
#include "kay/scene/CommandBuffer.h"
#include "kay/scene/Components.h"

namespace kay::sandbox
{
namespace
{

// The name of an object, and the event that comes from it.
struct ObjectSound
{
    std::string_view object;
    std::string_view event;
};
constexpr std::array kObjectSounds{
    ObjectSound{"Laptop", "Ambience.Fan"},      // shapespark-example-room.glb
    ObjectSound{"wall_vents", "Ambience.Vent"}, // test-level.glb, here and below
    ObjectSound{"tank", "Ambience.Machine"},
};

} // namespace

u32 addSceneSounds(scene::World& world, audio::SoundPlayer& player)
{
    std::array<std::optional<audio::SoundEventId>, kObjectSounds.size()> events;
    std::ranges::transform(kObjectSounds, events.begin(),
                           [&player](const ObjectSound& sound) { return player.find(sound.event); });
    u32 count = 0;
    scene::CommandBuffer commands(world);
    world.each<const scene::Name, const scene::MeshInstance>(
        [&](scene::Entity entity, const scene::Name& name, const scene::MeshInstance& mesh)
        {
            const auto* const found = std::ranges::find(kObjectSounds, name.text, &ObjectSound::object);
            if (found == kObjectSounds.end())
            {
                return;
            }
            if (const auto event = events[static_cast<usize>(found - kObjectSounds.begin())])
            {
                // The origin of a mesh can be anywhere, even in the middle of the room.
                const math::Vec3 middle = mesh.bounds().isEmpty() ? math::Vec3(0.0f) : mesh.bounds().center();
                commands.add(entity, game::SoundEmitter(player, *event, middle));
                ++count;
            }
        });
    commands.apply();
    return count;
}

} // namespace kay::sandbox
