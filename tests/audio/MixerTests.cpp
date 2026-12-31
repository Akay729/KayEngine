// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "AudioFixture.h"
#include "kay/audio/Mixer.h"

using namespace kay;
using namespace kay::audio;
using kay::tests::channelPeak;
using kay::tests::peak;
using kay::tests::render;
using kay::tests::sineSound;

namespace
{

// Longer than what a volume takes to change.
constexpr f64 kSettled = 0.02;

[[nodiscard]] Mixer makeMixer()
{
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    return std::move(*mixer);
}

// The largest difference between a sample and the next one of the same channel: a click is a large one.
[[nodiscard]] f32 largestStep(std::span<const f32> samples)
{
    f32 largest = 0.0f;
    for (usize i = Mixer::kChannels; i < samples.size(); ++i)
    {
        largest = std::max(largest, std::abs(samples[i] - samples[i - Mixer::kChannels]));
    }
    return largest;
}

// How many times the left channel goes from below 0 to above.
[[nodiscard]] u32 cycles(std::span<const f32> samples)
{
    u32 count = 0;
    for (usize i = Mixer::kChannels; i < samples.size(); i += Mixer::kChannels)
    {
        count += samples[i - Mixer::kChannels] < 0.0f && samples[i] >= 0.0f ? 1u : 0u;
    }
    return count;
}

} // namespace

TEST_CASE("audio::Mixer: without sounds it makes silence")
{
    Mixer mixer = makeMixer();
    CHECK(peak(render(mixer, 0.1)) == 0.0f);
    CHECK(mixer.statistics().voices == 0);
}

TEST_CASE("audio::Mixer: a sound is heard as it is, from its first sample to its last")
{
    Mixer mixer = makeMixer();
    const SoundData sine = sineSound(0.03);
    const VoiceId voice = mixer.play(mixer.addSound(sine));
    CHECK(voice.isValid());
    CHECK(mixer.isPlaying(voice));

    const std::vector<f32> samples = render(mixer, 0.05);
    f32 largestError = 0.0f;
    for (usize i = 0; i < samples.size(); ++i)
    {
        const usize frame = i / Mixer::kChannels;
        const f32 expected =
            frame < sine.samples.size() ? static_cast<f32>(sine.samples[frame]) / 32768.0f : 0.0f;
        largestError = std::max(largestError, std::abs(samples[i] - expected));
    }
    CHECK(largestError < 1e-4f);

    CHECK_FALSE(mixer.isPlaying(voice));
    CHECK(mixer.statistics().voices == 1);
    mixer.update();
    CHECK(mixer.statistics().voices == 0);
}

TEST_CASE("audio::Mixer: a voice has its volume from its first sample")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(1.0));
    const VoiceId voice = mixer.play(sine, {.volume = 0.25f});
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.125f).epsilon(0.001));

    // Then it changes without a click: 0.066 is the largest step of a sine of 1000 Hz and 0.5.
    mixer.setVolume(voice, 1.0f);
    CHECK(largestStep(render(mixer, kSettled)) < 0.07f);
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("audio::Mixer: the volume of a bus scales its sounds and no others")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(5.0));
    const VoiceId music = mixer.play(sine, {.bus = Bus::Music});
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.5f).epsilon(0.001));

    mixer.setBusVolume(Bus::Music, 0.5f);
    CHECK(mixer.busVolume(Bus::Music) == 0.5f);
    CHECK(mixer.busVolume(Bus::Effects) == 1.0f);
    CHECK(largestStep(render(mixer, kSettled)) < 0.07f);
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.25f).epsilon(0.001));

    // Main has them all.
    mixer.setBusVolume(Bus::Main, 0.5f);
    static_cast<void>(render(mixer, kSettled));
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.125f).epsilon(0.001));

    mixer.stop(music);
    static_cast<void>(render(mixer, kSettled));
    const VoiceId effect = mixer.play(sine, {.bus = Bus::Effects});
    CHECK(effect.isValid());
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.25f).epsilon(0.001));
}

TEST_CASE("audio::Mixer: a volume that changes in the silence is there when a sound starts")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(1.0));
    // As at the start of a game, before the device has asked for anything, and then after.
    mixer.setBusVolume(Bus::Music, 0.0f);
    SUBCASE("before the first block") {}
    SUBCASE("after some blocks")
    {
        static_cast<void>(render(mixer, 0.1));
        mixer.setBusVolume(Bus::Music, 1.0f);
        static_cast<void>(render(mixer, 0.1));
        mixer.setBusVolume(Bus::Music, 0.0f);
    }
    static_cast<void>(render(mixer, kSettled));
    const VoiceId voice = mixer.play(sine, {.bus = Bus::Music});
    CHECK(voice.isValid());
    CHECK(peak(render(mixer, 0.1)) == 0.0f);
}

TEST_CASE("audio::Mixer: two sounds add up")
{
    Mixer mixer = makeMixer();
    const SoundHandle quiet = mixer.addSound(sineSound(1.0, 0.25));
    const SoundHandle loud = mixer.addSound(sineSound(1.0, 0.7));
    CHECK(mixer.play(quiet).isValid());
    CHECK(mixer.play(loud, {.bus = Bus::Ambience}).isValid());
    CHECK(mixer.statistics().voices == 2);
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.95f).epsilon(0.001));

    // Above 1 too, and more than one voice can play the same sound.
    Mixer louder = makeMixer();
    const SoundHandle sine = louder.addSound(sineSound(1.0, 0.7));
    CHECK(louder.play(sine).isValid());
    CHECK(louder.play(sine).isValid());
    CHECK(peak(render(louder, 0.1)) == doctest::Approx(1.4f).epsilon(0.001));
}

TEST_CASE("audio::Mixer: after the stop only silence remains")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(5.0));
    const VoiceId voice = mixer.play(sine);
    // It ends at a peak, where a click would be the loudest.
    static_cast<void>(render(mixer, 0.10025));

    mixer.stop(voice);
    CHECK_FALSE(mixer.isPlaying(voice));
    const std::vector<f32> fade = render(mixer, 0.03);
    CHECK(peak(fade) > 0.1f);
    CHECK(largestStep(fade) < 0.07f);
    CHECK(peak(render(mixer, 0.1)) == 0.0f);

    CHECK(mixer.statistics().voices == 1);
    mixer.update();
    CHECK(mixer.statistics().voices == 0);
}

TEST_CASE("audio::Mixer: a voice that loops goes on until it is stopped")
{
    Mixer mixer = makeMixer();
    // 10 cycles: the end meets the start.
    const VoiceId voice = mixer.play(mixer.addSound(sineSound(0.01)), {.loops = true});
    const std::vector<f32> samples = render(mixer, 1.0);
    CHECK(cycles(samples) >= 998);
    CHECK(largestStep(samples) < 0.07f);
    mixer.update();
    CHECK(mixer.isPlaying(voice));
    mixer.stop(voice);
    static_cast<void>(render(mixer, kSettled));
    CHECK(peak(render(mixer, 0.1)) == 0.0f);
}

TEST_CASE("audio::Mixer: a pitch of 2 is an octave higher and lasts half as long")
{
    Mixer mixer = makeMixer();
    const VoiceId voice = mixer.play(mixer.addSound(sineSound(1.0)), {.pitch = 2.0f});
    const u32 count = cycles(render(mixer, 0.25));
    CHECK(count >= 498);
    CHECK(count <= 501);
    CHECK(mixer.isPlaying(voice));
    static_cast<void>(render(mixer, 0.3));
    CHECK_FALSE(mixer.isPlaying(voice));
}

TEST_CASE("audio::Mixer: a voice can start from the middle of its sound, without a click")
{
    Mixer mixer = makeMixer();
    // Half a second of silence, then a sine.
    SoundData sound = sineSound(1.0);
    std::fill_n(sound.samples.begin(), kSampleRate / 2, i16{0});
    const SoundHandle late = mixer.addSound(std::move(sound));
    // At a peak, where a click would be the loudest.
    const VoiceId voice = mixer.play(late, {.startFrame = kSampleRate / 2 + 12});
    CHECK(largestStep(render(mixer, kSettled)) < 0.07f);
    CHECK(peak(render(mixer, 0.1)) == doctest::Approx(0.5f).epsilon(0.001));
    static_cast<void>(render(mixer, 0.37));
    CHECK(mixer.isPlaying(voice));
    static_cast<void>(render(mixer, 0.02));
    CHECK_FALSE(mixer.isPlaying(voice));

    // One that loops goes back to its first sample, not to where it started.
    const VoiceId loop = mixer.play(late, {.loops = true, .startFrame = kSampleRate / 2});
    static_cast<void>(render(mixer, 0.55));
    CHECK(peak(render(mixer, 0.4)) == 0.0f);
    CHECK(mixer.isPlaying(loop));
}

TEST_CASE("audio::Mixer: the level of a bus is what is heard of it, and falls slowly")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(0.5));
    CHECK(mixer.play(sine, {.bus = Bus::Music}).isValid());
    mixer.setBusVolume(Bus::Music, 0.5f);
    mixer.setBusVolume(Bus::Main, 0.5f);
    CHECK(mixer.busLevel(Bus::Main) == 0.0f);
    static_cast<void>(render(mixer, kSettled));
    mixer.update();
    static_cast<void>(render(mixer, 0.2));
    mixer.update();
    CHECK(mixer.busLevel(Bus::Music) == doctest::Approx(0.25f).epsilon(0.2));
    CHECK(mixer.busLevel(Bus::Main) == doctest::Approx(0.125f).epsilon(0.2));
    CHECK(mixer.busLevel(Bus::Effects) == 0.0f);
    // Two updates between the same blocks are one.
    const f32 level = mixer.busLevel(Bus::Music);
    mixer.update();
    CHECK(mixer.busLevel(Bus::Music) == level);

    static_cast<void>(render(mixer, 0.4)); // the sound ends
    mixer.update();
    static_cast<void>(render(mixer, 0.2));
    mixer.update();
    CHECK(mixer.busLevel(Bus::Music) < 0.4f * level);
    CHECK(mixer.busLevel(Bus::Music) > 0.0f);
    static_cast<void>(render(mixer, 5.0));
    mixer.update();
    CHECK(mixer.busLevel(Bus::Main) < 1e-6f);
}

TEST_CASE("audio::Mixer: its clock is that of what it has mixed")
{
    Mixer mixer = makeMixer();
    CHECK(mixer.time() == 0);
    static_cast<void>(render(mixer, 1.0));
    // In whole blocks.
    CHECK(mixer.time() >= kSampleRate);
    CHECK(mixer.time() < kSampleRate + Mixer::kBlockFrames);
    CHECK(mixer.time() % Mixer::kBlockFrames == 0);
}

TEST_CASE("audio::Mixer: a sound with two channels keeps left and right apart")
{
    Mixer mixer = makeMixer();
    SoundData sound = sineSound(0.1, 0.5, 1000.0, 2);
    for (usize i = 1; i < sound.samples.size(); i += 2)
    {
        sound.samples[i] = 0;
    }
    CHECK(mixer.play(mixer.addSound(std::move(sound))).isValid());
    const std::vector<f32> samples = render(mixer, 0.05);
    CHECK(channelPeak(samples, 0) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(channelPeak(samples, 1) == 0.0f);
}

TEST_CASE("audio::Mixer: a voice with a direction is louder on its side, with the same power")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(5.0));
    const VoiceId voice = mixer.play(sine, {.direction = math::Vec3(0.0f, 0.0f, -1.0f)});
    // From its first sample, and from ahead as loud as one without a direction.
    std::vector<f32> samples = render(mixer, 0.05);
    CHECK(samples[24] ==
          doctest::Approx(0.5f).epsilon(0.001)); // the right one of the first peak is samples[25]
    CHECK(channelPeak(samples, 0) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(channelPeak(samples, 1) == doctest::Approx(0.5f).epsilon(0.001));
    for (const f32 side : {-1.0f, -0.5f, 0.3f, 1.0f})
    {
        CAPTURE(side);
        mixer.setDirection(voice, {side, 0.2f, 0.0f});
        // On its way there it does not click.
        CHECK(largestStep(render(mixer, kSettled)) < 0.1f);
        samples = render(mixer, 0.05);
        const f32 left = channelPeak(samples, 0);
        const f32 right = channelPeak(samples, 1);
        CHECK((left > right) == (side < 0.0f));
        CHECK(std::min(left, right) > 0.0f);
        CHECK(left * left + right * right == doctest::Approx(0.5f).epsilon(0.01));
    }
    mixer.stop(voice);
    static_cast<void>(render(mixer, kSettled));
    mixer.update();
    CHECK(mixer.statistics().voices == 0);

    // In the place of the voice before, one without a direction keeps its channels, and stays so.
    SoundData leftOnly = sineSound(1.0, 0.5, 1000.0, 2);
    for (usize i = 1; i < leftOnly.samples.size(); i += 2)
    {
        leftOnly.samples[i] = 0;
    }
    const SoundHandle stereo = mixer.addSound(std::move(leftOnly));
    const VoiceId plain = mixer.play(stereo);
    CHECK(plain.slot == voice.slot);
    mixer.setDirection(plain, {1.0f, 0.0f, 0.0f});
    samples = render(mixer, 0.05);
    CHECK(channelPeak(samples, 0) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(channelPeak(samples, 1) == 0.0f);
    mixer.stop(plain);
    static_cast<void>(render(mixer, kSettled));

    // With one, they are mixed together, and then heard from there.
    CHECK(mixer.play(stereo, {.direction = math::Vec3(1.0f, 0.0f, 0.0f)}).isValid());
    samples = render(mixer, 0.05);
    CHECK(channelPeak(samples, 1) == doctest::Approx(0.25f * std::sqrt(2.0f)).epsilon(0.02));
    CHECK(channelPeak(samples, 0) < 0.2f * channelPeak(samples, 1));
}

TEST_CASE("audio::Mixer: what is asked for in pieces is what is asked for at once")
{
    const auto play = [](Mixer& mixer)
    {
        CHECK(mixer.play(mixer.addSound(sineSound(0.2)), {.volume = 0.5f, .pitch = 1.3f}).isValid());
        mixer.setBusVolume(Bus::Effects, 0.7f);
    };
    Mixer whole = makeMixer();
    play(whole);
    const std::vector<f32> expected = render(whole, 0.3);

    Mixer pieces = makeMixer();
    play(pieces);
    std::vector<f32> samples(expected.size(), 99.0f);
    usize done = 0;
    for (const usize frames : {1u, 100u, 512u, 0u, 513u, 1700u, 7u, 1024u})
    {
        pieces.render(std::span(samples).subspan(done, frames * Mixer::kChannels));
        done += frames * Mixer::kChannels;
    }
    pieces.render(std::span(samples).subspan(done));
    CHECK((samples == expected));
}

TEST_CASE("audio::Mixer: a sound that is removed stops at once, and only that one")
{
    Mixer mixer = makeMixer();
    const SoundHandle first = mixer.addSound(sineSound(1.0, 0.5));
    const SoundHandle second = mixer.addSound(sineSound(1.0, 0.25));
    const VoiceId gone = mixer.play(first);
    const VoiceId stays = mixer.play(second);
    const u64 bytes = mixer.memoryBytes();
    static_cast<void>(render(mixer, 0.05));

    mixer.removeSound(first);
    CHECK_FALSE(mixer.isPlaying(gone));
    CHECK(mixer.isPlaying(stays));
    CHECK(mixer.statistics().sounds == 1);
    CHECK(static_cast<f64>(bytes - mixer.memoryBytes()) == doctest::Approx(96'000.0).epsilon(0.001));
    static_cast<void>(render(mixer, kSettled));
    CHECK(peak(render(mixer, 0.05)) == doctest::Approx(0.25f).epsilon(0.001));

    mixer.removeSound(first); // it is not there any more
    CHECK(mixer.statistics().sounds == 1);
}

TEST_CASE("audio::Mixer: with every voice taken a sound does not play until one ends")
{
    Mixer mixer = makeMixer();
    const SoundHandle quiet = mixer.addSound(sineSound(0.1, 0.01));
    std::vector<VoiceId> voices;
    for (u32 i = 0; i < Mixer::kMaxVoices; ++i)
    {
        voices.push_back(mixer.play(quiet));
        CHECK(voices.back().isValid());
    }
    CHECK_FALSE(mixer.play(quiet).isValid());
    CHECK(peak(render(mixer, 0.05)) ==
          doctest::Approx(0.01f * static_cast<f32>(Mixer::kMaxVoices)).epsilon(0.01));

    static_cast<void>(render(mixer, 0.1));
    mixer.update();
    CHECK(mixer.statistics().voices == 0);
    const VoiceId next = mixer.play(quiet);
    CHECK(next.isValid());
    // It has the place of one of those before, which does not stand for it.
    for (const VoiceId voice : voices)
    {
        CHECK_FALSE((voice == next));
        CHECK_FALSE(mixer.isPlaying(voice));
        mixer.stop(voice);
        mixer.setVolume(voice, 0.0f);
    }
    CHECK(mixer.isPlaying(next));
    CHECK(peak(render(mixer, 0.05)) == doctest::Approx(0.01f).epsilon(0.01));
    // No voice at all.
    mixer.stop({});
    CHECK_FALSE(mixer.isPlaying({}));
}

TEST_CASE("audio::Mixer: a mixer that moves goes on with what it plays")
{
    Mixer first = makeMixer();
    const VoiceId voice = first.play(first.addSound(sineSound(1.0)));
    static_cast<void>(render(first, 0.05));
    Mixer second = std::move(first);
    CHECK(second.isPlaying(voice));
    CHECK(peak(render(second, 0.05)) == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("audio::Mixer: render allocates nothing, and says how long it takes")
{
    Mixer mixer = makeMixer();
    const SoundHandle sine = mixer.addSound(sineSound(5.0, 0.1));
    for (u32 i = 0; i < 8; ++i)
    {
        CHECK(mixer.play(sine, {.pitch = 1.0f + 0.1f * static_cast<f32>(i)}).isValid());
    }
    std::vector<f32> block(usize{480} * Mixer::kChannels);
    tests::AllocationCounter counter;
    for (u32 i = 0; i < 110; ++i)
    {
        mixer.render(block);
        mixer.update();
    }
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0, counter.report());

    const MixerStatistics statistics = mixer.statistics();
    CHECK(statistics.voices == 8);
    CHECK(statistics.load > 0.0f);
    CHECK(statistics.worstLoad >= statistics.load);
}
