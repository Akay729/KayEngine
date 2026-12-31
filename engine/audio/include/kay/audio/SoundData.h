// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::io
{
class FileSystem;
}

namespace kay::audio
{

// Of everything that is mixed, in samples per second: a file with another rate is converted when it is read.
inline constexpr u32 kSampleRate = 48'000;

// A sound in memory, ready to be mixed.
struct SoundData
{
    std::vector<i16> samples; // at kSampleRate, those of the channels one after the other
    u32 channels = 1;         // 1, or 2: left and right

    [[nodiscard]] u64 frameCount() const { return samples.size() / channels; }
    [[nodiscard]] f64 seconds() const { return static_cast<f64>(frameCount()) / kSampleRate; }
};

// The longest that decodeSound makes, in seconds: what is longer is music, and is played as a StreamedSound.
inline constexpr u32 kMaxSoundSeconds = 60;

// Reads a WAV or Ogg Vorbis file, with one or two channels. nullopt (logged, with `name`) when `bytes` are
// not one, when it is empty or longer than kMaxSoundSeconds. From any thread, as the functions below.
[[nodiscard]] std::optional<SoundData> decodeSound(std::span<const std::byte> bytes, std::string_view name);
// The same from the file at `path`, such as "content:/sounds/bell.wav".
[[nodiscard]] std::optional<SoundData> loadSound(const io::FileSystem& files, std::string_view path);

// A sound that is decoded while it plays, a piece at a time: music, and what is long. In memory there is only
// its file, which in Vorbis is a tenth of the samples or less.
struct StreamedSound
{
    std::string name; // for the log
    std::vector<std::byte> file;
    u32 channels = 1;
    u64 frameCount = 0; // at kSampleRate
};

// Reads the start of a WAV or Ogg Vorbis file, with one or two channels, which can last up to
// kMaxStreamSeconds. nullopt (logged, with `name`) when `file` is not one. What is wrong further on, only who
// plays it finds out, and checkSound.
[[nodiscard]] std::optional<StreamedSound> openStream(std::vector<std::byte> file, std::string_view name);
[[nodiscard]] std::optional<StreamedSound> loadStream(const io::FileSystem& files, std::string_view path);
inline constexpr u32 kMaxStreamSeconds = 60 * 60;

// Decodes a whole file, up to kMaxStreamSeconds, and keeps nothing: for how many frames it lasts. nullopt
// (logged, with `name`) when something in it cannot be read. For kay-cook, so that a damaged file does not
// get to the game.
[[nodiscard]] std::optional<u64> checkSound(std::span<const std::byte> bytes, std::string_view name);

} // namespace kay::audio
