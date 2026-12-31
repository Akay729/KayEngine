// SPDX-License-Identifier: MIT
// Sounds made on the spot, and what a Mixer makes of them.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScratchDirectory.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/SoundData.h"
#include "kay/audio/SoundPlayer.h"
#include "kay/core/Memory.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"

namespace kay::tests
{

// A sine that goes from -`amplitude` to `amplitude`, the same in each channel. 1000 Hz has a sample at its
// peaks: 48 samples a cycle.
[[nodiscard]] inline audio::SoundData sineSound(f64 seconds, f64 amplitude = 0.5, f64 frequency = 1000.0,
                                                u32 channels = 1)
{
    audio::SoundData sound;
    sound.channels = channels;
    const auto frames = static_cast<u64>(std::llround(seconds * audio::kSampleRate));
    for (u64 frame = 0; frame < frames; ++frame)
    {
        const f64 angle = 2.0 * std::numbers::pi * frequency * static_cast<f64>(frame) / audio::kSampleRate;
        const auto sample = static_cast<i16>(std::lround(std::sin(angle) * amplitude * 32767.0));
        sound.samples.insert(sound.samples.end(), channels, sample);
    }
    shrinkToFit(sound.samples);
    return sound;
}

// A WAV file with the samples of `sound`, 16 bits each, that says to be at `sampleRate`.
[[nodiscard]] inline std::vector<std::byte> wavFile(const audio::SoundData& sound,
                                                    u32 sampleRate = audio::kSampleRate)
{
    std::vector<std::byte> file;
    const auto addText = [&file](const char* text)
    {
        for (; *text != '\0'; ++text)
        {
            file.push_back(static_cast<std::byte>(*text));
        }
    };
    const auto add = [&file](u32 value, u32 bytes)
    {
        for (u32 i = 0; i < bytes; ++i)
        {
            file.push_back(static_cast<std::byte>(value >> (8 * i) & 0xFF));
        }
    };
    const auto dataBytes = static_cast<u32>(sound.samples.size() * sizeof(i16));
    addText("RIFF");
    add(36 + dataBytes, 4);
    addText("WAVEfmt ");
    add(16, 4);
    add(1, 2); // PCM
    add(sound.channels, 2);
    add(sampleRate, 4);
    add(sampleRate * sound.channels * 2, 4);
    add(sound.channels * 2, 2);
    add(16, 2);
    addText("data");
    add(dataBytes, 4);
    for (const i16 sample : sound.samples)
    {
        add(static_cast<u16>(sample), 2);
    }
    shrinkToFit(file);
    return file;
}

// The next `seconds` of `mixer`, left and right one after the other.
[[nodiscard]] inline std::vector<f32> render(audio::Mixer& mixer, f64 seconds)
{
    const auto frames = static_cast<usize>(std::llround(seconds * audio::kSampleRate));
    // What render does not write is seen.
    std::vector<f32> samples(frames * audio::Mixer::kChannels, 99.0f);
    mixer.render(samples);
    return samples;
}

// The largest sample, either way.
[[nodiscard]] inline f32 peak(std::span<const f32> samples)
{
    f32 largest = 0.0f;
    for (const f32 sample : samples)
    {
        largest = std::max(largest, std::abs(sample));
    }
    return largest;
}

// The largest one of a channel: 0 is the left one, 1 the right one.
[[nodiscard]] inline f32 channelPeak(std::span<const f32> samples, u32 channel)
{
    f32 largest = 0.0f;
    for (usize i = channel; i < samples.size(); i += audio::Mixer::kChannels)
    {
        largest = std::max(largest, std::abs(samples[i]));
    }
    return largest;
}

// The largest difference between a sample and the next one of the same channel: a click is a large one.
[[nodiscard]] inline f32 largestStep(std::span<const f32> samples)
{
    f32 largest = 0.0f;
    for (usize i = audio::Mixer::kChannels; i < samples.size(); ++i)
    {
        largest = std::max(largest, std::abs(samples[i] - samples[i - audio::Mixer::kChannels]));
    }
    return largest;
}

// Plays the events that a test writes, and says which are playing.
struct EventsFixture
{
    ScratchDirectory scratch;
    io::FileSystem files;
    std::optional<audio::Mixer> mixer = audio::Mixer::create();
    std::optional<audio::SoundPlayer> player;

    // `events` are the members of "events" in a file of them (kay/audio/SoundBank.h). Their sounds can be
    // "long.wav", 10 s, and "short.wav", 0.1 s: a sine at 0.5.
    explicit EventsFixture(std::string_view events)
    {
        REQUIRE(mixer.has_value());
        REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
        REQUIRE(files.writeFileAtomic("content:/long.wav", wavFile(sineSound(10.0))));
        REQUIRE(files.writeFileAtomic("content:/short.wav", wavFile(sineSound(0.1))));
        const std::string text = std::string(R"({"version": 1, "events": {)") + std::string(events) + "}}";
        REQUIRE(files.writeTextAtomic("content:/test.sounds.json", text));
        player.emplace(*mixer);
        REQUIRE(player->load(files, "content:/test.sounds.json"));
    }

    // Those of the event with this name, as of the last update of the player, those that matter more first.
    [[nodiscard]] std::vector<audio::SoundInstanceInfo> playing(std::string_view event) const
    {
        const std::optional<audio::SoundEventId> id = player->find(event);
        REQUIRE(id.has_value());
        std::vector<audio::SoundInstanceInfo> infos;
        player->describe(infos);
        std::erase_if(infos, [&id](const audio::SoundInstanceInfo& info) { return info.event != *id; });
        return infos;
    }
};

} // namespace kay::tests
