// SPDX-License-Identifier: MIT
#include "kay/audio/SoundData.h"

#include <algorithm>

#include "Miniaudio.h"
#include "SoundDecoder.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::audio
{
namespace
{

// How much is decoded at a time: the length that a file declares is not to be trusted with the memory.
constexpr u64 kPieceFrames = 32'768;

// Whether `frames` are some, and not more than `maxSeconds`.
[[nodiscard]] bool isLengthValid(u64 frames, u32 maxSeconds, std::string_view name)
{
    if (frames == 0)
    {
        logError("Sound '{}': there is nothing in it", name);
        return false;
    }
    if (frames > u64{maxSeconds} * kSampleRate)
    {
        logError("Sound '{}': it is longer than {} s", name, maxSeconds);
        return false;
    }
    return true;
}

} // namespace

std::optional<SoundData> decodeSound(std::span<const std::byte> bytes, std::string_view name)
{
    KAY_PROFILE_ZONE("Decode sound");
    SoundDecoder decoder;
    if (!decoder.open(bytes, ma_format_s16, name))
    {
        return std::nullopt;
    }
    SoundData sound;
    sound.channels = decoder.channels();
    for (bool ended = false; !ended && sound.seconds() <= kMaxSoundSeconds;)
    {
        const usize before = sound.samples.size();
        sound.samples.resize(before + kPieceFrames * sound.channels);
        const std::optional<u64> read = decoder.read(sound.samples.data() + before, kPieceFrames);
        if (!read)
        {
            return std::nullopt;
        }
        sound.samples.resize(before + *read * sound.channels);
        ended = *read < kPieceFrames;
    }
    if (!isLengthValid(sound.frameCount(), kMaxSoundSeconds, name))
    {
        return std::nullopt;
    }
    shrinkToFit(sound.samples);
    return sound;
}

std::optional<SoundData> loadSound(const io::FileSystem& files, std::string_view path)
{
    const std::optional<std::vector<std::byte>> bytes = files.readFile(path);
    return bytes ? decodeSound(*bytes, path) : std::nullopt; // readFile has logged why
}

std::optional<StreamedSound> openStream(std::vector<std::byte> file, std::string_view name)
{
    KAY_PROFILE_ZONE("Open sound stream");
    SoundDecoder decoder;
    if (!decoder.open(file, ma_format_f32, name) || !isLengthValid(decoder.length(), kMaxStreamSeconds, name))
    {
        return std::nullopt;
    }
    StreamedSound sound;
    sound.name = name;
    sound.channels = decoder.channels();
    sound.frameCount = decoder.length();
    sound.file = std::move(file); // its bytes stay where they are, for the decoder that is about to go
    return sound;
}

std::optional<StreamedSound> loadStream(const io::FileSystem& files, std::string_view path)
{
    std::optional<std::vector<std::byte>> bytes = files.readFile(path);
    return bytes ? openStream(std::move(*bytes), path) : std::nullopt; // readFile has logged why
}

std::optional<u64> checkSound(std::span<const std::byte> bytes, std::string_view name)
{
    KAY_PROFILE_ZONE("Check sound");
    SoundDecoder decoder;
    if (!decoder.open(bytes, ma_format_s16, name))
    {
        return std::nullopt;
    }
    std::vector<i16> piece(kPieceFrames * decoder.channels());
    u64 frames = 0;
    for (bool ended = false; !ended && frames <= u64{kMaxStreamSeconds} * kSampleRate;)
    {
        const std::optional<u64> read = decoder.read(piece.data(), kPieceFrames);
        if (!read)
        {
            return std::nullopt;
        }
        frames += *read;
        ended = *read < kPieceFrames;
    }
    return isLengthValid(frames, kMaxStreamSeconds, name) ? std::optional(frames) : std::nullopt;
}

} // namespace kay::audio
