// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "kay/audio/Bus.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"

namespace kay::audio
{

class Mixer;

// What the player chooses about the sound.
struct AudioSettings
{
    // Of each bus, from 0 to 1, in the order of kBuses.
    std::array<f32, kBusCount> volumes{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    // While the window of the game does not have the keyboard.
    bool muteInBackground = true;
};

// What a bus at `volume`, from 0 to 1, multiplies its sounds by: the square, because the ear hears ratios,
// and a volume that multiplies by itself changes little near 1 and all at once near 0.
[[nodiscard]] constexpr f32 volumeGain(f32 volume)
{
    return volume * volume;
}

// Gives `mixer` the volumes; all silent when `settings` mutes the game in the background, where it is without
// `hasFocus`. Once a frame.
void applySettings(Mixer& mixer, const AudioSettings& settings, bool hasFocus);

// Registers the variables that are `settings`: audio.volume.main, audio.volume.effects, audio.volume.music,
// audio.volume.voices, audio.volume.interface, audio.volume.ambience and audio.muteInBackground. They are the
// player's, and remembered (CVarFlags::Saved). `settings` must outlive the registry.
void registerCVars(CVarRegistry& registry, AudioSettings& settings);

} // namespace kay::audio
