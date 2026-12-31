// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <span>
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

// The longest that decodeSound makes, in seconds: what is longer is music, which is not kept in memory.
inline constexpr u32 kMaxSoundSeconds = 60;

// Reads a WAV file, with one or two channels. nullopt (logged, with `name`) when `bytes` are not one, when it
// is empty or longer than kMaxSoundSeconds. From any thread.
[[nodiscard]] std::optional<SoundData> decodeSound(std::span<const std::byte> bytes, std::string_view name);
// The same from the file at `path`, such as "content:/sounds/bell.wav".
[[nodiscard]] std::optional<SoundData> loadSound(const io::FileSystem& files, std::string_view path);

} // namespace kay::audio
