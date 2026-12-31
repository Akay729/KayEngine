// SPDX-License-Identifier: MIT
#include "kay/audio/SoundData.h"

#include <algorithm>

#include "Miniaudio.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::audio
{
namespace
{

// How much is decoded at a time: the length that a file declares is not to be trusted with the memory.
constexpr u64 kPieceFrames = 32'768;

} // namespace

std::optional<SoundData> decodeSound(std::span<const std::byte> bytes, std::string_view name)
{
    KAY_PROFILE_ZONE("Decode sound");
    ma_decoder decoder;
    ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 0, kSampleRate);
    config.encodingFormat = ma_encoding_format_wav;
    if (const ma_result result = ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder);
        result != MA_SUCCESS)
    {
        logError("Sound '{}': it is not a WAV file that can be read ({})", name,
                 ma_result_description(result));
        return std::nullopt;
    }
    SoundData sound;
    sound.channels = decoder.outputChannels;
    bool valid = sound.channels == 1 || sound.channels == 2;
    if (!valid)
    {
        logError("Sound '{}': it has {} channels, and only 1 or 2 can be played", name, sound.channels);
    }
    while (valid)
    {
        const usize before = sound.samples.size();
        sound.samples.resize(before + kPieceFrames * sound.channels);
        ma_uint64 read = 0;
        const ma_result result =
            ma_decoder_read_pcm_frames(&decoder, sound.samples.data() + before, kPieceFrames, &read);
        sound.samples.resize(before + read * sound.channels);
        if (sound.frameCount() > u64{kMaxSoundSeconds} * kSampleRate)
        {
            logError("Sound '{}': it is longer than {} s", name, kMaxSoundSeconds);
            valid = false;
        }
        else if (result != MA_SUCCESS && result != MA_AT_END)
        {
            logError("Sound '{}': reading it failed ({})", name, ma_result_description(result));
            valid = false;
        }
        else if (read < kPieceFrames)
        {
            break;
        }
    }
    ma_decoder_uninit(&decoder);
    if (valid && sound.samples.empty())
    {
        logError("Sound '{}': there is nothing in it", name);
        valid = false;
    }
    if (!valid)
    {
        return std::nullopt;
    }
    sound.samples.shrink_to_fit();
    return sound;
}

std::optional<SoundData> loadSound(const io::FileSystem& files, std::string_view path)
{
    const std::optional<std::vector<std::byte>> bytes = files.readFile(path);
    return bytes ? decodeSound(*bytes, path) : std::nullopt; // readFile has logged why
}

} // namespace kay::audio
