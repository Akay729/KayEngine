// SPDX-License-Identifier: MIT
// The sounds that are decoded while they play: Mixer::addStream, on what SoundData.h reads.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AudioFixture.h"
#include "ScopedLogLevel.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/SoundData.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"

using namespace kay;
using namespace kay::audio;
using kay::tests::channelPeak;
using kay::tests::largestStep;
using kay::tests::peak;
using kay::tests::render;
using kay::tests::sineSound;
using kay::tests::wavFile;

namespace
{

// Of a sine of 1000 Hz and 0.5, whose largest step is 0.066.
constexpr f32 kSmooth = 0.07f;

[[nodiscard]] std::vector<std::byte> vorbisFile()
{
    const std::filesystem::path path = std::filesystem::path(KAY_TEST_DATA_DIR) / "audio/data/two_sines.ogg";
    std::optional<std::vector<std::byte>> bytes = readBinaryFile(path);
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

[[nodiscard]] StreamedSound streamOf(std::vector<std::byte> file)
{
    std::optional<StreamedSound> stream = openStream(std::move(file), "the test");
    REQUIRE(stream.has_value());
    return std::move(*stream);
}

// The next `seconds`, a frame of the game after the other.
[[nodiscard]] std::vector<f32> play(Mixer& mixer, f64 seconds, JobSystem* jobs = nullptr)
{
    constexpr f64 kFrameSeconds = 1.0 / 60.0;
    std::vector<f32> samples;
    for (i64 frame = 0; frame < std::llround(seconds / kFrameSeconds); ++frame)
    {
        mixer.update();
        if (jobs != nullptr)
        {
            jobs->waitForAll(); // the test does not take as long as the sound
        }
        const std::vector<f32> next = render(mixer, kFrameSeconds);
        samples.insert(samples.end(), next.begin(), next.end());
    }
    return samples;
}

} // namespace

TEST_CASE("audio::Mixer: a streamed sound is what the same sound is in memory")
{
    std::optional<JobSystem> jobs;
    SUBCASE("without a job system") {}
    SUBCASE("with one thread")
    {
        jobs = JobSystem::create({.threadCount = 1});
    }
    SUBCASE("with four threads")
    {
        jobs = JobSystem::create({.threadCount = 4});
    }
    JobSystem* const usedJobs = jobs ? &*jobs : nullptr;
    // Longer than what is decoded ahead, and not a whole number of pieces.
    const SoundData sound = sineSound(3.21, 0.5, 700.0, 2);
    std::optional<Mixer> inMemory = Mixer::create();
    std::optional<Mixer> streamed = Mixer::create(usedJobs);
    REQUIRE((inMemory.has_value() && streamed.has_value()));
    const VoiceId first = inMemory->play(inMemory->addSound(sound), {.volume = 0.5f});
    const VoiceId second = streamed->play(streamed->addStream(streamOf(wavFile(sound))), {.volume = 0.5f});
    const std::vector<f32> expected = play(*inMemory, 3.5);
    const std::vector<f32> heard = play(*streamed, 3.5, usedJobs);
    REQUIRE(expected.size() == heard.size());
    f32 difference = 0.0f;
    for (usize i = 0; i < heard.size(); ++i)
    {
        difference = std::max(difference, std::abs(heard[i] - expected[i]));
    }
    CHECK(difference < 1e-4f);
    CHECK(peak(heard) == doctest::Approx(0.25f).epsilon(0.001));
    CHECK_FALSE(inMemory->isPlaying(first));
    CHECK_FALSE(streamed->isPlaying(second));
    CHECK(streamed->statistics().lateFrames == 0);
    streamed->update();
    CHECK(streamed->statistics().voices == 0);
}

TEST_CASE("audio::Mixer: a long streamed sound plays without holes, in little memory")
{
    std::optional<JobSystem> jobs = JobSystem::create({.threadCount = 2});
    std::optional<Mixer> mixer = Mixer::create(&*jobs);
    REQUIRE(mixer.has_value());
    // Too long to be in memory.
    const u64 empty = mixer->memoryBytes();
    std::vector<std::byte> file = wavFile(sineSound(70.0));
    const usize fileBytes = file.size();
    const VoiceId voice = mixer->play(mixer->addStream(streamOf(std::move(file))));
    for (u32 i = 0; i < 7; ++i)
    {
        const std::vector<f32> samples = play(*mixer, 9.9, &*jobs);
        CHECK(largestStep(samples) < kSmooth);
        CHECK(channelPeak(samples, 0) == doctest::Approx(0.5f).epsilon(0.001));
    }
    CHECK(mixer->isPlaying(voice));
    CHECK(mixer->statistics().lateFrames == 0);
    CHECK(mixer->memoryBytes() - empty - fileBytes < 256 * 1024);
}

TEST_CASE("audio::Mixer: Ogg Vorbis is read whole and in pieces")
{
    const std::vector<std::byte> file = vorbisFile();
    const std::optional<SoundData> whole = decodeSound(file, "the test");
    REQUIRE(whole.has_value());
    CHECK(whole->channels == 2);
    CHECK(whole->frameCount() == 2 * kSampleRate);
    CHECK((checkSound(file, "the test") == std::optional<u64>(2 * kSampleRate)));
    // What it was before it was compressed.
    const SoundData sine = sineSound(2.0);
    f32 error = 0.0f;
    for (usize i = 0; i < sine.samples.size(); ++i)
    {
        error =
            std::max(error, std::abs(static_cast<f32>(whole->samples[2 * i] - sine.samples[i])) / 32768.0f);
    }
    CHECK(error < 0.04f);

    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    const StreamedSound stream = streamOf(file);
    CHECK(stream.channels == 2);
    CHECK(stream.frameCount == 2 * kSampleRate);
    const SoundHandle sound = mixer->addStream(stream);
    // Its end meets its start: three times around, nobody hears where.
    const VoiceId loop = mixer->play(sound, {.loops = true});
    const std::vector<f32> samples = play(*mixer, 7.0);
    CHECK(largestStep(samples) < kSmooth + 0.01f);
    CHECK(mixer->isPlaying(loop));
    f32 difference = 0.0f;
    for (usize i = 0; i < samples.size(); ++i)
    {
        const f32 expected = static_cast<f32>(whole->samples[i % whole->samples.size()]) / 32768.0f;
        difference = std::max(difference, std::abs(samples[i] - expected));
    }
    CHECK(difference < 1e-3f);
    CHECK(mixer->statistics().lateFrames == 0);

    // From the middle, after the few milliseconds in which it fades in. In a new mixer, where it starts with
    // the first block.
    mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    const u64 start = 70'001;
    CHECK(mixer->play(mixer->addStream(stream), {.startFrame = start}).isValid());
    const std::vector<f32> rest = play(*mixer, 0.5);
    difference = 0.0f;
    for (usize i = 2 * 600; i < rest.size(); ++i)
    {
        const f32 expected = static_cast<f32>(whole->samples[2 * start + i]) / 32768.0f;
        difference = std::max(difference, std::abs(rest[i] - expected));
    }
    CHECK(difference < 1e-3f);
    CHECK(peak(play(*mixer, 0.2)) > 0.0f);
    static_cast<void>(play(*mixer, 0.1));
    CHECK(mixer->statistics().voices == 0);
    CHECK(mixer->statistics().lateFrames == 0);
}

TEST_CASE("audio::Mixer: a streamed sound whose pieces are late is silent, and then goes on")
{
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    const VoiceId voice = mixer->play(mixer->addStream(streamOf(wavFile(sineSound(5.0)))));
    // A second without a frame of the game: it has half of it.
    const std::vector<f32> samples = render(*mixer, 1.0);
    const std::span<const f32> all(samples);
    CHECK(peak(all.first(all.size() / 2)) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(peak(all.last(all.size() / 4)) == 0.0f);
    CHECK(mixer->isPlaying(voice));
    mixer->update();
    CHECK(mixer->statistics().lateFrames > kSampleRate / 4);
    CHECK(mixer->statistics().lateFrames < 3 * kSampleRate / 4);
    // From where it was: nothing is lost but the time.
    const u64 late = mixer->statistics().lateFrames;
    CHECK(peak(play(*mixer, 4.4)) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(mixer->isPlaying(voice));
    static_cast<void>(play(*mixer, 0.3));
    CHECK_FALSE(mixer->isPlaying(voice));
    CHECK(mixer->statistics().lateFrames == late);
}

TEST_CASE("audio::Mixer: a streamed sound that goes away takes its job with it")
{
    std::optional<JobSystem> jobs = JobSystem::create({.threadCount = 4});
    std::optional<Mixer> mixer = Mixer::create(&*jobs);
    REQUIRE(mixer.has_value());
    const StreamedSound stream = streamOf(vorbisFile());
    for (u32 i = 0; i < 50; ++i)
    {
        const SoundHandle sound = mixer->addStream(stream);
        CHECK(mixer->play(sound).isValid());
        CHECK(mixer->play(sound, {.loops = true, .startFrame = 1000}).isValid());
        // While it is being decoded, or just after.
        if (i % 2 == 0)
        {
            static_cast<void>(render(*mixer, 0.01));
            mixer->update();
        }
        mixer->removeSound(sound);
        CHECK(mixer->statistics().voices == 0);
    }
    // The job system can end before.
    CHECK(mixer->play(mixer->addStream(stream)).isValid());
    jobs.reset();
    mixer.reset();
}

TEST_CASE("audio::openStream: what is not a sound is an error, and a damaged one does no harm")
{
    const tests::ExpectedErrors expected;
    CHECK_FALSE(openStream({}, "nothing").has_value());
    CHECK_FALSE(openStream(std::vector<std::byte>(5000, std::byte{7}), "noise").has_value());
    CHECK_FALSE(openStream(wavFile(sineSound(0.0)), "empty").has_value());
    CHECK_FALSE(openStream(wavFile(sineSound(0.1, 0.5, 1000.0, 3)), "three channels").has_value());
    CHECK_FALSE(checkSound({}, "nothing").has_value());

    const std::vector<std::byte> file = vorbisFile();
    std::optional<Mixer> mixer = Mixer::create();
    REQUIRE(mixer.has_value());
    // Cut short, and with bytes that are not its own, always the same ones.
    u32 random = 1;
    for (u32 i = 0; i < 200; ++i)
    {
        CAPTURE(i);
        std::vector<std::byte> damaged = file;
        for (u32 change = 0; change <= i % 8; ++change)
        {
            random = random * 1'664'525u + 1'013'904'223u;
            // Half of them in the headers, which are less than a quarter of the file.
            const usize range = change % 2 == 0 ? damaged.size() : damaged.size() / 4;
            damaged[(random >> 8) % range] = static_cast<std::byte>(random >> 3);
        }
        if (i % 4 == 0)
        {
            damaged.resize(damaged.size() * (i % 40) / 40);
        }
        static_cast<void>(checkSound(damaged, "damaged"));
        if (std::optional<StreamedSound> stream = openStream(std::move(damaged), "damaged"))
        {
            const u64 start = std::min<u64>(stream->frameCount - 1, 30'000);
            const SoundHandle sound = mixer->addStream(std::move(*stream));
            CHECK(mixer->play(sound, {.loops = true, .startFrame = start}).isValid());
            static_cast<void>(play(*mixer, 0.2));
            mixer->removeSound(sound);
        }
    }
}
