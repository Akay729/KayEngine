// SPDX-License-Identifier: MIT
#include "kay/audio/AudioSettings.h"

#include <format>

#include "kay/audio/Mixer.h"

namespace kay::audio
{

void applySettings(Mixer& mixer, const AudioSettings& settings, bool hasFocus)
{
    const bool muted = settings.muteInBackground && !hasFocus;
    for (const Bus bus : kBuses)
    {
        const f32 volume = settings.volumes[static_cast<usize>(bus)];
        mixer.setBusVolume(bus, muted && bus == Bus::Main ? 0.0f : volumeGain(volume));
    }
}

void registerCVars(CVarRegistry& registry, AudioSettings& settings)
{
    for (const Bus bus : kBuses)
    {
        const std::string name = std::format("audio.volume.{}", cvarValueName(toString(bus)));
        const std::string description =
            bus == Bus::Main ? "How loud everything is"
                             : std::format("How loud the sounds of the bus {} are", toString(bus));
        registry.addReal({name, description, CVarFlags::Saved}, settings.volumes[static_cast<usize>(bus)],
                         0.0f, 1.0f);
    }
    registry.addBool(
        {"audio.muteInBackground", "Silent while the window does not have the keyboard", CVarFlags::Saved},
        settings.muteInBackground);
}

} // namespace kay::audio
