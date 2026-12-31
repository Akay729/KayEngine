// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "AudioFixture.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/SoundPlayer.h"
#include "kay/io/FileSystem.h"

using namespace kay;
using namespace kay::audio;
using kay::math::Vec3;
using kay::tests::channelPeak;
using kay::tests::peak;
using kay::tests::render;
using kay::tests::sineSound;
using kay::tests::wavFile;

namespace
{

// Longer than what a volume takes to change.
constexpr f64 kSettled = 0.05;

// Of who is at `position`, looks along -z, and has turned left by `yaw`.
[[nodiscard]] math::Mat4 earsAt(const Vec3& position, f32 yaw = 0.0f)
{
    return glm::inverse(glm::rotate(glm::translate(math::Mat4(1.0f), position), yaw, Vec3(0.0f, 1.0f, 0.0f)));
}

// A mixer, a player, and the files that it reads: "long.wav", 10 s at 0.5, "short.wav", 0.2 s, and "a.wav" to
// "d.wav", 0.05 s.
struct Fixture
{
    tests::ScratchDirectory scratch;
    io::FileSystem files;
    std::optional<Mixer> mixer = Mixer::create();
    std::optional<SoundPlayer> player;

    explicit Fixture(std::string_view events)
    {
        REQUIRE(mixer.has_value());
        REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
        write("long.wav", 10.0);
        write("short.wav", 0.2);
        for (const std::string_view name : {"a.wav", "b.wav", "c.wav", "d.wav"})
        {
            write(name, 0.05);
        }
        player.emplace(*mixer);
        REQUIRE(load(events));
    }

    void write(std::string_view name, f64 seconds) const
    {
        REQUIRE(
            files.writeFileAtomic(std::string("content:/") + std::string(name), wavFile(sineSound(seconds))));
    }
    [[nodiscard]] bool load(std::string_view events)
    {
        const std::string text = std::string(R"({"version": 1, "events": {)") + std::string(events) + "}}";
        REQUIRE(files.writeTextAtomic("content:/test.sounds.json", text));
        return player->load(files, "content:/test.sounds.json");
    }
    [[nodiscard]] SoundEventId event(std::string_view name) const
    {
        const std::optional<SoundEventId> found = player->find(name);
        REQUIRE(found.has_value());
        return *found;
    }
    // A frame of the game, then `seconds` of sound.
    [[nodiscard]] std::vector<f32> frame(f64 seconds)
    {
        player->update();
        mixer->update();
        return render(*mixer, seconds);
    }
    // The loudest sample, once every volume has got where it goes.
    [[nodiscard]] f32 loudness()
    {
        static_cast<void>(frame(kSettled));
        return peak(frame(0.01));
    }
    [[nodiscard]] std::vector<SoundInstanceInfo> instances() const
    {
        std::vector<SoundInstanceInfo> infos;
        player->describe(infos);
        return infos;
    }
};

} // namespace

TEST_CASE("audio::SoundPlayer: plays an event until its sound ends")
{
    Fixture fixture(R"("Bell": {"sounds": ["short.wav"], "volume": 0.5})");
    CHECK(fixture.player->eventCount() == 1);
    CHECK_FALSE(fixture.player->find("Drum").has_value());
    const SoundInstanceId bell = fixture.player->play(fixture.event("Bell"), {.volume = 0.5f});
    CHECK(fixture.player->isPlaying(bell));
    CHECK(peak(fixture.frame(0.1)) == doctest::Approx(0.125f).epsilon(0.001));
    CHECK(fixture.player->realCount() == 1);

    static_cast<void>(fixture.frame(0.15));
    CHECK(peak(fixture.frame(0.1)) == 0.0f);
    CHECK_FALSE(fixture.player->isPlaying(bell));
    CHECK(fixture.player->instanceCount() == 0);
    CHECK_FALSE(fixture.player->isPlaying({}));
    fixture.player->stop({});
}

TEST_CASE("audio::SoundPlayer: an instance that is stopped is not heard any more")
{
    Fixture fixture(R"("Hum": {"sounds": ["short.wav"], "loops": true})");
    const SoundInstanceId hum = fixture.player->play(fixture.event("Hum"));
    // Longer than its sound.
    static_cast<void>(fixture.frame(1.0));
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    fixture.player->stop(hum);
    CHECK_FALSE(fixture.player->isPlaying(hum));
    CHECK(fixture.loudness() == 0.0f);
}

TEST_CASE("audio::SoundPlayer: picks every sound, and never the same twice in a row")
{
    Fixture fixture(R"("Step": {"sounds": ["a.wav", "b.wav", "c.wav", "d.wav"], "volume": [0.5, 1],
                                "maxInstances": 1},
                       "Alone": {"sounds": ["a.wav"]})");
    const SoundEventId step = fixture.event("Step");
    std::array<u32, 4> times{};
    std::optional<u32> before;
    std::set<f32> volumes;
    for (u32 i = 0; i < 200; ++i)
    {
        CHECK(fixture.player->play(step).isValid());
        fixture.player->update();
        const std::vector<SoundInstanceInfo> infos = fixture.instances();
        REQUIRE(infos.size() == 1);
        CHECK((before != infos[0].sound));
        before = infos[0].sound;
        ++times.at(infos[0].sound);
        volumes.insert(infos[0].loudness);
        CHECK(infos[0].loudness >= 0.5f);
        CHECK(infos[0].loudness <= 1.0f);
        static_cast<void>(render(*fixture.mixer, 0.02));
        fixture.mixer->update();
    }
    for (const u32 count : times)
    {
        CHECK(count > 25);
        CHECK(count < 75);
    }
    CHECK(volumes.size() > 150);
    // Without others there is no choice.
    CHECK(fixture.player->play(fixture.event("Alone")).isValid());
    CHECK(fixture.player->play(fixture.event("Alone")).isValid());
}

TEST_CASE("audio::SoundPlayer: the limit of an event stops the oldest, or the quietest, or refuses")
{
    Fixture fixture(R"("Oldest": {"sounds": ["long.wav"], "maxInstances": 2, "whenFull": "stop-oldest"},
                       "Quietest": {"sounds": ["long.wav"], "maxInstances": 2, "whenFull": "stop-quietest"},
                       "Refuse": {"sounds": ["long.wav"], "maxInstances": 2, "whenFull": "refuse"})");
    SoundPlayer& player = *fixture.player;
    const auto play = [&](std::string_view name, f32 volume)
    {
        return player.play(fixture.event(name), {.volume = volume});
    };

    // In the same frame, and in different ones.
    const std::array oldest{play("Oldest", 1.0f), play("Oldest", 0.1f), play("Oldest", 0.1f)};
    CHECK_FALSE(player.isPlaying(oldest[0]));
    CHECK(player.isPlaying(oldest[1]));
    static_cast<void>(fixture.frame(kSettled));
    CHECK(play("Oldest", 0.1f).isValid());
    CHECK_FALSE(player.isPlaying(oldest[1]));
    CHECK(player.isPlaying(oldest[2]));

    const std::array quietest{play("Quietest", 0.5f), play("Quietest", 0.2f), play("Quietest", 0.3f)};
    CHECK(player.isPlaying(quietest[0]));
    CHECK_FALSE(player.isPlaying(quietest[1]));
    CHECK(player.isPlaying(quietest[2]));
    // It is the quietest itself.
    CHECK_FALSE(play("Quietest", 0.1f).isValid());
    CHECK(player.isPlaying(quietest[2]));

    const std::array refuse{play("Refuse", 0.1f), play("Refuse", 0.1f), play("Refuse", 1.0f)};
    CHECK(player.isPlaying(refuse[0]));
    CHECK(player.isPlaying(refuse[1]));
    CHECK_FALSE(refuse[2].isValid());
    CHECK(player.instanceCount() == 6);
}

TEST_CASE("audio::SoundPlayer: a sound with a place gets quieter with the distance")
{
    Fixture fixture(R"("Fan": {"sounds": ["long.wav"], "distance": [1, 11], "attenuation": "linear"},
                       "Voice": {"sounds": ["long.wav"]})");
    SoundPlayer& player = *fixture.player;
    player.setListener(earsAt({100.0f, 0.0f, 0.0f}));
    const SoundInstanceId fan = player.play(fixture.event("Fan"), {.position = Vec3(100.0f, 0.0f, 0.5f)});
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    player.setPosition(fan, {100.0f, 0.0f, -6.0f});
    CHECK(fixture.loudness() == doctest::Approx(0.25f).epsilon(0.01));
    // It is the listener that comes nearer.
    player.setListener(earsAt({100.0f, 0.0f, -2.5f}));
    CHECK(fixture.loudness() == doctest::Approx(0.375f).epsilon(0.01));
    player.setVolume(fan, 0.5f);
    CHECK(fixture.loudness() == doctest::Approx(0.1875f).epsilon(0.01));
    player.stop(fan);

    // Without distances the place does not count, and without a place it is where one hears from.
    const SoundInstanceId voice = player.play(fixture.event("Voice"), {.position = Vec3(0.0f)});
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    player.stop(voice);
    CHECK(player.play(fixture.event("Fan")).isValid());
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
}

TEST_CASE("audio::SoundPlayer: a sound is louder in the ear on its side")
{
    Fixture fixture(R"("Fan": {"sounds": ["long.wav"], "distance": [1, 11], "attenuation": "linear"},
                       "Voice": {"sounds": ["long.wav"]})");
    SoundPlayer& player = *fixture.player;
    const auto ears = [&fixture]
    {
        static_cast<void>(fixture.frame(kSettled));
        const std::vector<f32> samples = fixture.frame(0.01);
        return std::array{channelPeak(samples, 0), channelPeak(samples, 1)};
    };
    const SoundInstanceId fan = player.play(fixture.event("Fan"), {.position = Vec3(-1.0f, 0.0f, 0.0f)});
    std::array<f32, 2> heard = ears();
    CHECK(heard[0] > 5.0f * heard[1]);
    CHECK(heard[1] > 0.0f);
    // On the right, and from ahead.
    player.setPosition(fan, {1.0f, 0.0f, 0.0f});
    heard = ears();
    CHECK(heard[1] > 5.0f * heard[0]);
    player.setPosition(fan, {0.0f, 0.0f, -1.0f});
    heard = ears();
    CHECK(heard[0] == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(heard[1] == doctest::Approx(0.5f).epsilon(0.01));
    // Who listens turns to the left: it is on the right now, and as far as before.
    player.setListener(earsAt(Vec3(0.0f), 0.5f * math::kPi));
    heard = ears();
    CHECK(heard[1] > 5.0f * heard[0]);
    CHECK(heard[1] == doctest::Approx(0.5f * std::sqrt(2.0f)).epsilon(0.02));
    // The nearer it is, the more it is all around.
    player.setListener(earsAt(Vec3(0.0f)));
    player.setPosition(fan, {0.05f, 0.0f, 0.0f});
    heard = ears();
    CHECK(heard[1] > heard[0]);
    CHECK(heard[1] < 1.15f * heard[0]);
    player.stop(fan);

    // Without a place it is the same in both.
    CHECK(player.play(fixture.event("Voice"), {.position = Vec3(-1.0f, 0.0f, 0.0f)}).isValid());
    heard = ears();
    CHECK(heard[0] == heard[1]);
}

TEST_CASE("audio::SoundPlayer: what is too far is not mixed, and goes on from where it would be")
{
    // 1 s without anything, 1 s of a sine, then nothing.
    Fixture fixture(R"("Bell": {"sounds": ["short.wav"]})");
    SoundData late = sineSound(3.0);
    for (usize i = 0; i < late.samples.size(); ++i)
    {
        if (i < audio::kSampleRate || i >= usize{2} * audio::kSampleRate)
        {
            late.samples[i] = 0;
        }
    }
    REQUIRE(fixture.files.writeFileAtomic("content:/late.wav", wavFile(late)));
    REQUIRE(fixture.load(R"("Late": {"sounds": ["late.wav"], "distance": [1, 10]},
                            "Loop": {"sounds": ["late.wav"], "distance": [1, 10], "loops": true})"));
    SoundPlayer& player = *fixture.player;
    const Vec3 near(0.0f);
    const Vec3 far(50.0f, 0.0f, 0.0f);

    std::string_view name;
    SUBCASE("a sound that plays once")
    {
        name = "Late";
    }
    SUBCASE("a sound that loops")
    {
        name = "Loop";
    }
    const SoundInstanceId instance = player.play(fixture.event(name), {.position = near});
    CHECK(peak(fixture.frame(0.5)) == 0.0f);
    CHECK(fixture.mixer->statistics().voices == 1);
    CHECK_FALSE(fixture.instances().front().isVirtual);

    player.setPosition(instance, far);
    static_cast<void>(fixture.frame(kSettled));
    static_cast<void>(fixture.frame(0.95)); // 1.5 s from the start
    CHECK(fixture.mixer->statistics().voices == 0);
    CHECK(player.isPlaying(instance));
    CHECK(player.realCount() == 0);
    REQUIRE(fixture.instances().size() == 1);
    CHECK(fixture.instances().front().isVirtual);

    // It is in the middle of the sine now, and at 2 s it is silent again.
    player.setPosition(instance, near);
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(fixture.mixer->statistics().voices == 1);
    static_cast<void>(fixture.frame(0.42));
    CHECK(peak(fixture.frame(0.06)) > 0.0f); // up to 2.04 s
    CHECK(peak(fixture.frame(0.5)) == 0.0f);

    // Its end comes even if nobody hears it; the one that loops starts again, 1.5 s after the end.
    player.setPosition(instance, far);
    static_cast<void>(fixture.frame(2.0)); // 4.54 s
    player.setPosition(instance, near);
    if (name == "Late")
    {
        static_cast<void>(fixture.frame(0.01));
        CHECK_FALSE(player.isPlaying(instance));
    }
    else
    {
        CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    }
}

TEST_CASE("audio::SoundPlayer: a streamed event plays as the others do, and stays out of the memory")
{
    // A ramp from silence to 0.5 in 10 s: how loud it is says where it is.
    Fixture fixture(R"("Bell": {"sounds": ["short.wav"]})");
    SoundData ramp = sineSound(10.0);
    const auto count = static_cast<f32>(ramp.samples.size());
    for (usize i = 0; i < ramp.samples.size(); ++i)
    {
        ramp.samples[i] = static_cast<i16>(static_cast<f32>(ramp.samples[i]) * static_cast<f32>(i) / count);
    }
    REQUIRE(fixture.files.writeFileAtomic("content:/ramp.wav", wavFile(ramp)));
    const u64 before = fixture.mixer->memoryBytes();
    REQUIRE(fixture.load(R"("Music": {"sounds": ["ramp.wav"], "streams": true, "distance": [1, 10]},
                            "InMemory": {"sounds": ["ramp.wav"], "distance": [1, 10]})"));
    // Its file, and its samples: as they are both 16 bits, twice the same.
    const u64 bytes = ramp.samples.size() * sizeof(i16);
    CHECK(fixture.mixer->memoryBytes() - before >= 2 * bytes);
    CHECK(fixture.mixer->memoryBytes() - before < 2 * bytes + 1024);
    CHECK(fixture.mixer->statistics().sounds == 3);

    SoundPlayer& player = *fixture.player;
    const SoundInstanceId instance = player.play(fixture.event("Music"), {.position = Vec3(0.0f)});
    const auto play = [&fixture](f64 seconds)
    {
        f32 loudest = 0.0f;
        for (u32 i = 0; i < static_cast<u32>(std::lround(seconds / 0.1)); ++i)
        {
            loudest = peak(fixture.frame(0.1));
        }
        return loudest;
    };
    CHECK(play(2.0) == doctest::Approx(0.1f).epsilon(0.02));
    CHECK(fixture.mixer->statistics().voices == 1);
    // Too far to be heard, it is not decoded, and goes on from where it would be.
    player.setPosition(instance, Vec3(50.0f, 0.0f, 0.0f));
    static_cast<void>(play(4.0));
    CHECK(fixture.mixer->statistics().voices == 0);
    player.setPosition(instance, Vec3(0.0f));
    CHECK(play(1.0) == doctest::Approx(0.35f).epsilon(0.02));
    CHECK(play(2.9) == doctest::Approx(0.495f).epsilon(0.02));
    static_cast<void>(play(0.3));
    CHECK_FALSE(player.isPlaying(instance));
    CHECK(fixture.mixer->statistics().lateFrames == 0);
}

TEST_CASE("audio::SoundPlayer: a sound that starts too far is virtual from the start")
{
    Fixture fixture(R"("Bell": {"sounds": ["short.wav"], "distance": [1, 10]})");
    const SoundInstanceId bell =
        fixture.player->play(fixture.event("Bell"), {.position = Vec3(0.0f, 0.0f, 20.0f)});
    CHECK(bell.isValid());
    CHECK(peak(fixture.frame(0.1)) == 0.0f);
    CHECK(fixture.mixer->statistics().voices == 0);
    CHECK(fixture.player->isPlaying(bell));
    static_cast<void>(fixture.frame(0.15));
    fixture.player->update();
    CHECK_FALSE(fixture.player->isPlaying(bell));
}

TEST_CASE("audio::SoundPlayer: what a silent bus has is not mixed")
{
    Fixture fixture(R"("Song": {"sounds": ["long.wav"], "bus": "music"},
                       "Hit": {"sounds": ["long.wav"]})");
    CHECK(fixture.player->play(fixture.event("Song")).isValid());
    CHECK(fixture.player->play(fixture.event("Hit")).isValid());
    static_cast<void>(fixture.frame(kSettled));
    CHECK(fixture.player->realCount() == 2);
    fixture.mixer->setBusVolume(Bus::Music, 0.0f);
    CHECK(fixture.loudness() == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(fixture.player->realCount() == 1);
    CHECK(fixture.mixer->statistics().voices == 1);
    // All of them, as in the background.
    fixture.mixer->setBusVolume(Bus::Main, 0.0f);
    CHECK(fixture.loudness() == 0.0f);
    CHECK(fixture.mixer->statistics().voices == 0);
    fixture.mixer->setBusVolume(Bus::Main, 1.0f);
    fixture.mixer->setBusVolume(Bus::Music, 1.0f);
    static_cast<void>(fixture.frame(kSettled));
    CHECK(fixture.player->realCount() == 2);
    CHECK(fixture.player->instanceCount() == 2);
}

TEST_CASE("audio::SoundPlayer: with too many sounds, those that matter more are heard")
{
    Fixture fixture(R"("Rain": {"sounds": ["long.wav"], "volume": 0.01, "priority": 10},
                       "Speech": {"sounds": ["long.wav"], "volume": 0.005, "priority": 80})");
    SoundPlayer& player = *fixture.player;
    const SoundInstanceId quietest = player.play(fixture.event("Rain"), {.volume = 0.5f});
    for (u32 i = 1; i < SoundPlayer::kMaxRealVoices; ++i)
    {
        CHECK(player.play(fixture.event("Rain")).isValid());
    }
    static_cast<void>(fixture.frame(kSettled));
    CHECK(player.realCount() == SoundPlayer::kMaxRealVoices);

    // One more that is as loud as the others stays out, and one that is louder does not.
    const auto isVirtual = [&](SoundInstanceId id)
    {
        const std::vector<SoundInstanceInfo> infos = fixture.instances();
        const auto found = std::ranges::find(infos, id, &SoundInstanceInfo::id);
        REQUIRE(found != infos.end());
        return found->isVirtual;
    };
    const SoundInstanceId late = player.play(fixture.event("Rain"), {.volume = 0.5f});
    static_cast<void>(fixture.frame(kSettled));
    CHECK(isVirtual(late));
    CHECK_FALSE(isVirtual(quietest));
    // A little louder is not enough to take a voice, nor is a little quieter to lose it.
    player.setVolume(late, 0.6f);
    static_cast<void>(fixture.frame(kSettled));
    CHECK(isVirtual(late));
    player.setVolume(late, 0.7f);
    static_cast<void>(fixture.frame(kSettled));
    CHECK_FALSE(isVirtual(late));
    CHECK(isVirtual(quietest));
    player.setVolume(late, 0.45f);
    static_cast<void>(fixture.frame(kSettled));
    CHECK_FALSE(isVirtual(late));
    player.setVolume(late, 0.3f);
    static_cast<void>(fixture.frame(kSettled));
    CHECK(isVirtual(late));
    CHECK_FALSE(isVirtual(quietest));
    // Speech is quieter than the rain, and matters more.
    const SoundInstanceId speech = player.play(fixture.event("Speech"));
    static_cast<void>(fixture.frame(kSettled));
    CHECK_FALSE(isVirtual(speech));
    CHECK(isVirtual(quietest));
    CHECK(player.realCount() == SoundPlayer::kMaxRealVoices);
    CHECK(player.instanceCount() == SoundPlayer::kMaxRealVoices + 2);
    // When it ends, the place goes back.
    player.stop(speech);
    static_cast<void>(fixture.frame(kSettled));
    CHECK((!isVirtual(quietest) || !isVirtual(late)));

    // Every place is taken: only what matters more than something gets in.
    while (player.instanceCount() < SoundPlayer::kMaxInstances)
    {
        CHECK(player.play(fixture.event("Rain")).isValid());
    }
    CHECK_FALSE(player.play(fixture.event("Rain"), {.volume = 0.1f}).isValid());
    CHECK(player.play(fixture.event("Speech")).isValid());
    CHECK(player.instanceCount() == SoundPlayer::kMaxInstances);
}

TEST_CASE("audio::SoundPlayer: a file of events is taken whole or not at all")
{
    Fixture fixture(R"("Bell": {"sounds": ["short.wav"]})");
    const u32 sounds = fixture.mixer->statistics().sounds;
    CHECK(sounds == 1);
    {
        const tests::ExpectedErrors expected;
        CHECK_FALSE(fixture.load(R"("Drum": {"sounds": ["a.wav", "missing.wav"]})"));
        CHECK_FALSE(fixture.load(R"("Drum": {"sounds": ["a.wav"]}, "Bell": {"sounds": ["b.wav"]})"));
        CHECK_FALSE(fixture.player->load(fixture.files, "content:/missing.sounds.json"));
    }
    CHECK(fixture.player->eventCount() == 1);
    CHECK(fixture.mixer->statistics().sounds == sounds);

    // Another one, which has a sound of the first.
    REQUIRE(fixture.load(R"("Drum": {"sounds": ["a.wav", "short.wav"]})"));
    CHECK(fixture.player->eventCount() == 2);
    CHECK(fixture.mixer->statistics().sounds == 2);
    CHECK(fixture.player->event(fixture.event("Drum")).name == "Drum");

    // The player takes its sounds away with it.
    CHECK(fixture.player->play(fixture.event("Drum")).isValid());
    static_cast<void>(fixture.frame(0.01));
    fixture.player.reset();
    CHECK(fixture.mixer->statistics().sounds == 0);
    CHECK(fixture.mixer->statistics().voices == 0);
}

TEST_CASE("audio::SoundPlayer: a frame allocates nothing")
{
    Fixture fixture(R"("Fan": {"sounds": ["long.wav"], "distance": [1, 10], "loops": true})");
    SoundPlayer& player = *fixture.player;
    for (u32 i = 0; i < 100; ++i)
    {
        CHECK(
            player.play(fixture.event("Fan"), {.position = Vec3(static_cast<f32>(i), 0.0f, 0.0f)}).isValid());
    }
    std::vector<SoundInstanceInfo> infos;
    player.update();
    player.describe(infos);
    tests::AllocationCounter counter;
    for (u32 i = 0; i < 100; ++i)
    {
        // Every one of them comes near and goes away.
        player.setListener(earsAt({static_cast<f32>(i), 0.0f, 0.0f}));
        player.update();
        player.describe(infos);
        fixture.mixer->update();
    }
    counter.stop();
    CHECK_MESSAGE(counter.count() == 0, counter.report());
    CHECK(infos.size() == 100);
}
