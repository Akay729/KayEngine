// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Miniaudio.h"
#include "SoundDecoder.h"
#include "kay/audio/SoundData.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"

namespace kay::audio
{

// What a voice reads of a StreamedSound: a ring of samples that a job fills ahead, and the thread of the
// audio empties. That thread never waits: when a piece is late it plays silence, and goes on from there
// afterwards.
//
// The rest is for the main thread. It does not move: miniaudio and the job keep its address.
class SoundStream
{
public:
    // What is decoded at a time, and the ring: half a second, which is how long a frame can last before the
    // sound breaks.
    static constexpr u32 kPieceFrames = 6'144; // 128 ms, 12 blocks of the Mixer
    static constexpr u32 kRingFrames = 4 * kPieceFrames;

    // From `startFrame`, below the length of `sound`, whose file must outlive it: `sound` itself can move.
    // With `loops` it starts again from the first one, without an end.
    SoundStream(const StreamedSound& sound, u64 startFrame, bool loops);
    // Waits for its job. No voice may read it any more.
    ~SoundStream();
    SoundStream(const SoundStream&) = delete;
    SoundStream& operator=(const SoundStream&) = delete;

    // For the voice.
    [[nodiscard]] ma_data_source* source() { return &m_source.base; }
    // Once a frame: starts a job when there is place for a piece. Without a job system, or in one that has
    // only this thread, it decodes here.
    void update(JobSystem* jobs);
    // The frames of silence played in the place of late ones since the last call.
    [[nodiscard]] u64 takeLateFrames() { return m_late.exchange(0, std::memory_order_relaxed); }
    [[nodiscard]] u64 heapBytes() const;

private:
    // miniaudio wants its part first.
    struct Source
    {
        ma_data_source_base base;
        SoundStream* stream;
    };
    static ma_result readSource(ma_data_source* source, void* frames, ma_uint64 count, ma_uint64* read);
    static ma_result seekSource(ma_data_source* source, ma_uint64 frame);
    static ma_result formatOfSource(ma_data_source* source, ma_format* format, ma_uint32* channels,
                                    ma_uint32* sampleRate, ma_channel* map, size_t mapCapacity);
    static const ma_data_source_vtable kTable;

    // On the thread of the audio: true when there is nothing more, now or later.
    [[nodiscard]] bool read(std::span<f32> samples, u64& framesRead);
    // On a thread of the job system, one at a time.
    void decode();
    // False at the end of the sound, or when it is damaged.
    [[nodiscard]] bool decodePiece(std::span<f32> piece, u64& frames);
    [[nodiscard]] bool hasPlace() const;

    Source m_source{};
    std::string m_name; // for the log
    std::span<const std::byte> m_file;
    u64 m_startFrame;
    bool m_loops;
    u32 m_channels;
    std::vector<f32> m_ring;
    std::optional<SoundDecoder> m_decoder; // from the first piece on
    // In frames since the start: the first is written by the job and the second by the thread of the audio.
    // The frame i is at i % kRingFrames, and a piece never goes around the end.
    std::atomic<u64> m_written = 0;
    std::atomic<u64> m_read = 0;
    std::atomic<bool> m_ended = false; // nothing more will be written
    std::atomic<u64> m_late = 0;
    JobSystem* m_jobs = nullptr; // the one of the last `update`
    Job m_job;
};

} // namespace kay::audio
