// SPDX-License-Identifier: MIT
#include <chrono>
#include <optional>
#include <thread>

#include <doctest/doctest.h>

#include "AudioFixture.h"
#include "ScopedLogLevel.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/Output.h"
#include "kay/core/Time.h"

using namespace kay;
using namespace kay::audio;
using kay::tests::sineSound;

namespace
{

// Runs `output` and `mixer`, a frame every millisecond, until `voice` has ended. False after 10 seconds.
[[nodiscard]] bool playToTheEnd(Output& output, Mixer& mixer, VoiceId voice)
{
    const Stopwatch stopwatch;
    while (mixer.isPlaying(voice))
    {
        if (stopwatch.elapsedSeconds() > 10.0)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        mixer.update();
        output.update();
    }
    return true;
}

} // namespace

// The tests never open the device of the system: they would be heard, and a machine may have none.

TEST_CASE("audio::Output: silent, the sounds last as long as on a device")
{
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    Output output(*mixer, {.silent = true});
    CHECK(output.isSilent());
    CHECK(output.deviceName().empty());
    CHECK(output.backendName() == "Null");
    CHECK(output.latencySeconds() > 0.01f);

    const Stopwatch stopwatch;
    const VoiceId voice = mixer->play(mixer->addSound(sineSound(0.2)));
    CHECK(playToTheEnd(output, *mixer, voice));
    CHECK(stopwatch.elapsedSeconds() > 0.1);
}

TEST_CASE("audio::Output: the game changes everything while the thread of the audio plays")
{
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    Output output(*mixer, {.silent = true});
    const SoundHandle stays = mixer->addSound(sineSound(0.02, 0.1));

    const Stopwatch stopwatch;
    u32 played = 0;
    for (u32 i = 0; stopwatch.elapsedSeconds() < 0.5; ++i)
    {
        const SoundHandle comes = mixer->addSound(sineSound(0.05, 0.1));
        const VoiceId a = mixer->play(stays, {.pitch = 1.5f});
        const VoiceId b = mixer->play(comes, {.bus = Bus::Music, .loops = true});
        played += a.isValid() && b.isValid() ? 1u : 0u;
        mixer->setBusVolume(Bus::Music, static_cast<f32>(i % 10) / 10.0f);
        mixer->setVolume(b, 0.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(i % 3));
        if (i % 2 == 0)
        {
            mixer->stop(b);
        }
        mixer->removeSound(comes);
        mixer->update();
        output.update();
    }
    CHECK(played > 0);
    CHECK(mixer->statistics().sounds == 1);
}

// Run by the entry of ctest that hides the devices.
TEST_CASE("audio::Output: without a device it plays to nothing" * doctest::skip())
{
    const tests::ExpectedErrors expected;
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    Output output(*mixer);
    CHECK(output.isSilent());
    CHECK(output.backendName() == "Null");
    // Longer than the time after which it tries again.
    const VoiceId voice = mixer->play(mixer->addSound(sineSound(1.3)));
    CHECK(playToTheEnd(output, *mixer, voice));
    CHECK(output.isSilent());
}
