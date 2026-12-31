// SPDX-License-Identifier: MIT
#pragma once

// The sound of the sandbox: the mixer, the device it plays on, the volumes, and the events of
// content:/sounds/sandbox.sounds.json, which the game plays, and the panel too. Compiled into the tests too
// (tests/sandbox/).

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "kay/audio/AudioSettings.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/Output.h"
#include "kay/audio/SoundPlayer.h"
#include "kay/core/CVar.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/game/ContactSounds.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/World.h"

namespace kay::sandbox
{

class GameAudio
{
public:
    // The volumes (audio::registerCVars): before `start`, so that the settings are read in between.
    void registerCVars(CVarRegistry& registry);

    // Opens the device of the system, or none with `silent`, and reads the events and their sounds from
    // `files`. `jobs` decodes the music (audio::Mixer::create). `playedFirst` is the name of an event to play
    // at the start, unless it is empty. False (logged) when something cannot be read, there is no such event,
    // or there is no mixer. Without a device it goes on in silence.
    [[nodiscard]] bool start(const io::FileSystem& files, JobSystem* jobs, bool silent,
                             std::string_view playedFirst = {});

    // Once a frame, after the steps of the game, with the camera that hears and the world of the emitters
    // (game::SoundEmitter). The first one plays the event of `start`, where the camera is.
    void update(scene::World& world, const scene::Camera& camera, bool windowHasFocus);

    // The section "Audio", in the current ImGui window.
    void drawPanelSection();

    // The rest only after `start`.
    [[nodiscard]] audio::Mixer& mixer() { return *m_mixer; }
    [[nodiscard]] audio::SoundPlayer& player() { return *m_player; }
    // For GameLoop::setSounds: the footsteps and the hits.
    [[nodiscard]] game::ContactSounds& contacts() { return *m_contacts; }
    [[nodiscard]] const audio::Output& output() const { return *m_output; }
    [[nodiscard]] u64 memoryBytes() const { return m_mixer->memoryBytes() + sizeof(audio::SoundPlayer); }

private:
    void drawBuses();
    void drawEvents();
    void drawInstances();

    audio::AudioSettings m_settings;
    std::optional<audio::Mixer> m_mixer;
    std::optional<audio::SoundPlayer> m_player;        // after the mixer, which it plays with
    std::optional<game::ContactSounds> m_contacts;     // after the player, for the same reason
    std::unique_ptr<audio::Output> m_output;           // after the mixer
    std::optional<audio::SoundEventId> m_playedFirst;  // none once it plays
    math::Vec3 m_listener{0.0f};                       // where the camera was
    std::vector<audio::SoundInstanceInfo> m_instances; // drawInstances's working memory
};

} // namespace kay::sandbox
