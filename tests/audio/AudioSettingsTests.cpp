// SPDX-License-Identifier: MIT
#include <optional>

#include <doctest/doctest.h>

#include "kay/audio/AudioSettings.h"
#include "kay/audio/Mixer.h"
#include "kay/core/CVar.h"

using namespace kay;
using namespace kay::audio;

TEST_CASE("audio::AudioSettings: the volumes are variables that are remembered")
{
    AudioSettings settings;
    CVarRegistry registry;
    registerCVars(registry, settings);
    CHECK(registry.execute("audio.volume.music 0.5").succeeded);
    CHECK(settings.volumes[static_cast<usize>(Bus::Music)] == 0.5f);
    CHECK(registry.execute("audio.muteInBackground off").succeeded);
    CHECK_FALSE(settings.muteInBackground);
    for (const char* name : {"audio.volume.main", "audio.volume.effects", "audio.volume.voices",
                             "audio.volume.interface", "audio.volume.ambience"})
    {
        const CVar* const variable = registry.find(name);
        REQUIRE(variable != nullptr);
        CHECK(hasFlag(variable->flags(), CVarFlags::Saved));
    }
}

TEST_CASE("audio::AudioSettings: the mixer gets the square of the volumes")
{
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    AudioSettings settings;
    settings.volumes[static_cast<usize>(Bus::Main)] = 0.8f;
    settings.volumes[static_cast<usize>(Bus::Voices)] = 0.5f;
    applySettings(*mixer, settings, true);
    CHECK(mixer->busVolume(Bus::Main) == doctest::Approx(0.64f));
    CHECK(mixer->busVolume(Bus::Voices) == doctest::Approx(0.25f));
    CHECK(mixer->busVolume(Bus::Music) == 1.0f);

    // In the background.
    applySettings(*mixer, settings, false);
    CHECK(mixer->busVolume(Bus::Main) == 0.0f);
    CHECK(mixer->busVolume(Bus::Voices) == doctest::Approx(0.25f));
    settings.muteInBackground = false;
    applySettings(*mixer, settings, false);
    CHECK(mixer->busVolume(Bus::Main) == doctest::Approx(0.64f));
}
