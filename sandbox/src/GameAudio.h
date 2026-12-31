// SPDX-License-Identifier: MIT
#pragma once

// The sound of the sandbox: the mixer, the device it plays on, the volumes, and a sound to try them with.
// Compiled into the tests too (tests/sandbox/).

#include <memory>
#include <optional>
#include <string_view>

#include "kay/audio/AudioSettings.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/Output.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"

namespace kay::sandbox
{

class GameAudio
{
public:
    // The volumes (audio::registerCVars): before `start`, so that the settings are read in between.
    void registerCVars(CVarRegistry& registry);

    // Opens the device of the system, or none with `silent`, and reads the sounds from `files`: the test one,
    // and `playedFirst`, a name in content:/sounds/, when it is not empty. False (logged) when one of them
    // cannot be read, or there is no mixer. Without a device it goes on in silence.
    [[nodiscard]] bool start(const io::FileSystem& files, bool silent, std::string_view playedFirst = {});

    // Once a frame. The first one plays the sound of `start`.
    void update(bool windowHasFocus);

    // The section "Audio", in the current ImGui window.
    void drawPanelSection();

    // The rest only after `start`.
    [[nodiscard]] audio::Mixer& mixer() { return *m_mixer; }
    [[nodiscard]] const audio::Output& output() const { return *m_output; }
    [[nodiscard]] u64 memoryBytes() const { return m_mixer->memoryBytes(); }

private:
    audio::AudioSettings m_settings;
    std::optional<audio::Mixer> m_mixer;
    std::unique_ptr<audio::Output> m_output; // after the mixer, which it plays
    audio::SoundHandle m_testSound;
    audio::SoundHandle m_playedFirst; // none once it plays
    // What the panel plays.
    audio::VoiceId m_testVoice;
    audio::Bus m_testBus = audio::Bus::Effects;
    bool m_testLoops = false;
};

} // namespace kay::sandbox
