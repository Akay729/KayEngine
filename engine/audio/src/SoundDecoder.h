// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "Miniaudio.h"
#include "kay/core/Types.h"

namespace kay::audio
{

// Reads the samples of a WAV or Ogg Vorbis file with one or two channels, at kSampleRate whatever its own is.
// What goes wrong is logged with the name of the file. It does not move: miniaudio keeps its address.
class SoundDecoder
{
public:
    SoundDecoder() = default;
    ~SoundDecoder();
    SoundDecoder(const SoundDecoder&) = delete;
    SoundDecoder& operator=(const SoundDecoder&) = delete;

    // Once. `bytes` must stay until the end.
    [[nodiscard]] bool open(std::span<const std::byte> bytes, ma_format format, std::string_view name);
    [[nodiscard]] u32 channels() const { return m_decoder.outputChannels; }
    // How many frames the file says to have: it is not to be trusted with the memory.
    [[nodiscard]] u64 length();
    // The next `count` frames into `frames`, in the format of `open`. Fewer only at the end of the sound;
    // nullopt when the file is damaged.
    [[nodiscard]] std::optional<u64> read(void* frames, u64 count);
    // The next one read will be `frame`.
    [[nodiscard]] bool seek(u64 frame);

private:
    ma_decoder m_decoder{};
    std::string m_name;
    bool m_open = false;
};

} // namespace kay::audio
