// SPDX-License-Identifier: MIT
#include "SoundDecoder.h"

#include <algorithm>

#include "kay/audio/SoundData.h"
#include "kay/core/Log.h"

namespace kay::audio
{
namespace
{

// Of what the file says to be in its first bytes: miniaudio would otherwise try one format after the other.
[[nodiscard]] ma_encoding_format encodingOf(std::span<const std::byte> bytes)
{
    constexpr std::string_view kOgg = "OggS";
    const std::string_view start(reinterpret_cast<const char*>(bytes.data()),
                                 std::min(bytes.size(), kOgg.size()));
    return start == kOgg ? ma_encoding_format_vorbis : ma_encoding_format_wav;
}

} // namespace

SoundDecoder::~SoundDecoder()
{
    if (m_open)
    {
        ma_decoder_uninit(&m_decoder);
    }
}

bool SoundDecoder::open(std::span<const std::byte> bytes, ma_format format, std::string_view name)
{
    m_name = name;
    ma_decoder_config config = ma_decoder_config_init(format, 0, kSampleRate);
    config.encodingFormat = encodingOf(bytes);
    if (const ma_result result = ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &m_decoder);
        result != MA_SUCCESS)
    {
        logError("Sound '{}': it is not a WAV or Ogg Vorbis file that can be read ({})", m_name,
                 ma_result_description(result));
        return false;
    }
    m_open = true;
    if (channels() != 1 && channels() != 2)
    {
        logError("Sound '{}': it has {} channels, and only 1 or 2 can be played", m_name, channels());
        return false;
    }
    return true;
}

u64 SoundDecoder::length()
{
    ma_uint64 frames = 0;
    return ma_decoder_get_length_in_pcm_frames(&m_decoder, &frames) == MA_SUCCESS ? frames : 0;
}

std::optional<u64> SoundDecoder::read(void* frames, u64 count)
{
    ma_uint64 read = 0;
    const ma_result result = ma_decoder_read_pcm_frames(&m_decoder, frames, count, &read);
    if (result != MA_SUCCESS && result != MA_AT_END)
    {
        logError("Sound '{}': reading it failed ({})", m_name, ma_result_description(result));
        return std::nullopt;
    }
    return read;
}

bool SoundDecoder::seek(u64 frame)
{
    const ma_result result = ma_decoder_seek_to_pcm_frame(&m_decoder, frame);
    if (result != MA_SUCCESS)
    {
        logError("Sound '{}': going to its frame {} failed ({})", m_name, frame,
                 ma_result_description(result));
    }
    return result == MA_SUCCESS;
}

} // namespace kay::audio
