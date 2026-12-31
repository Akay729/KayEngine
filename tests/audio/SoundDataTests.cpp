// SPDX-License-Identifier: MIT
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "AudioFixture.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/audio/SoundData.h"
#include "kay/io/FileSystem.h"

using namespace kay;
using namespace kay::audio;
using kay::tests::sineSound;
using kay::tests::wavFile;

TEST_CASE("audio::decodeSound: a WAV file gives its samples")
{
    // Longer than what is decoded at a time.
    const SoundData sine = sineSound(1.5, 0.5, 440.0, 2);
    const std::optional<SoundData> sound = decodeSound(wavFile(sine), "sine.wav");
    REQUIRE(sound.has_value());
    CHECK(sound->channels == 2);
    CHECK(sound->frameCount() == 72'000);
    CHECK(sound->seconds() == doctest::Approx(1.5));
    CHECK((sound->samples == sine.samples));
}

TEST_CASE("audio::decodeSound: another sample rate is converted to that of the mixer")
{
    const std::optional<SoundData> sound = decodeSound(wavFile(sineSound(1.0), 24'000), "sine.wav");
    REQUIRE(sound.has_value());
    // The same samples at half the rate last twice as long.
    CHECK(sound->channels == 1);
    CHECK(sound->seconds() == doctest::Approx(2.0).epsilon(0.001));
}

TEST_CASE("audio::decodeSound: what is not a sound is an error and not a crash")
{
    const tests::ExpectedErrors expected;
    const std::vector<std::byte> file = wavFile(sineSound(0.1));

    CHECK_FALSE(decodeSound({}, "empty").has_value());
    CHECK_FALSE(decodeSound(std::vector(1000, std::byte{0x5A}), "noise").has_value());
    // The header alone, and a header cut short.
    CHECK_FALSE(decodeSound(std::span(file).first(44), "header").has_value());
    CHECK_FALSE(decodeSound(std::span(file).first(30), "half a header").has_value());

    // Cut in the middle of the samples: those that are there.
    const std::optional<SoundData> half = decodeSound(std::span(file).first(44 + 4800), "half");
    REQUIRE(half.has_value());
    CHECK(half->frameCount() == 2400);

    CHECK_FALSE(decodeSound(wavFile(sineSound(0.1, 0.5, 440.0, 6)), "six channels").has_value());
    // 61 seconds of nothing, at a rate that makes the file small.
    SoundData longest;
    longest.samples.resize(usize{61} * 1000);
    CHECK_FALSE(decodeSound(wavFile(longest, 1000), "too long").has_value());
}

TEST_CASE("audio::loadSound: reads from the file system, and a missing file is an error and not a crash")
{
    const tests::ScratchDirectory scratch;
    const std::vector<std::byte> file = wavFile(sineSound(0.1));
    io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
    REQUIRE(files.writeFileAtomic("content:/sine.wav", file));

    const std::optional<SoundData> sound = loadSound(files, "content:/sine.wav");
    REQUIRE(sound.has_value());
    CHECK(sound->frameCount() == 4800);

    const tests::ExpectedErrors expected;
    CHECK_FALSE(loadSound(files, "content:/missing.wav").has_value());
}
