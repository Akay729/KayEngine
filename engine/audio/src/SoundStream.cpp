// SPDX-License-Identifier: MIT
#include "SoundStream.h"

#include <algorithm>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"

namespace kay::audio
{

const ma_data_source_vtable SoundStream::kTable{&SoundStream::readSource,
                                                &SoundStream::seekSource,
                                                &SoundStream::formatOfSource,
                                                nullptr,
                                                nullptr,
                                                nullptr,
                                                0};

SoundStream::SoundStream(const StreamedSound& sound, u64 startFrame, bool loops)
    : m_name(sound.name), m_file(sound.file), m_startFrame(startFrame), m_loops(loops),
      m_channels(sound.channels), m_ring(usize{kRingFrames} * sound.channels),
      m_job([this](u32, u32, u32) { decode(); })
{
    ma_data_source_config config = ma_data_source_config_init();
    config.vtable = &kTable;
    const ma_result result = ma_data_source_init(&config, &m_source.base);
    KAY_ASSERT_MSG(result == MA_SUCCESS, "It only fails without a table");
    static_cast<void>(result);
    m_source.stream = this;
}

SoundStream::~SoundStream()
{
    // A job system that has ended has finished its jobs before.
    if (!m_job.isDone())
    {
        m_jobs->wait(m_job);
    }
    ma_data_source_uninit(&m_source.base);
}

void SoundStream::update(JobSystem* jobs)
{
    if (!m_job.isDone() || !hasPlace())
    {
        return;
    }
    if (jobs == nullptr || jobs->threadCount() == 1)
    {
        decode();
        return;
    }
    m_jobs = jobs;
    jobs->submit(m_job);
}

u64 SoundStream::heapBytes() const
{
    return kay::heapBytes(m_ring);
}

bool SoundStream::hasPlace() const
{
    // An old m_read only makes it look fuller than it is.
    return !m_ended.load(std::memory_order_relaxed) &&
           m_written.load(std::memory_order_relaxed) - m_read.load(std::memory_order_acquire) <=
               kRingFrames - kPieceFrames;
}

void SoundStream::decode()
{
    KAY_PROFILE_ZONE("Decode sound stream");
    if (!m_decoder)
    {
        m_decoder.emplace();
        if (!m_decoder->open(m_file, ma_format_f32, m_name) ||
            (m_startFrame > 0 && !m_decoder->seek(m_startFrame)))
        {
            m_ended.store(true, std::memory_order_release); // already logged why
            return;
        }
    }
    while (hasPlace())
    {
        const u64 written = m_written.load(std::memory_order_relaxed);
        const usize first = usize{written % kRingFrames} * m_channels;
        u64 frames = 0;
        const bool goesOn =
            decodePiece(std::span(m_ring).subspan(first, usize{kPieceFrames} * m_channels), frames);
        m_written.store(written + frames, std::memory_order_release);
        if (!goesOn)
        {
            m_ended.store(true, std::memory_order_release);
        }
    }
}

bool SoundStream::decodePiece(std::span<f32> piece, u64& frames)
{
    bool atStart = false;
    while (frames < kPieceFrames)
    {
        const std::optional<u64> read =
            m_decoder->read(piece.data() + frames * m_channels, kPieceFrames - frames);
        // The end right after the start: there is nothing to go around.
        if (!read || (*read == 0 && atStart))
        {
            return false;
        }
        frames += *read;
        atStart = false;
        if (frames < kPieceFrames)
        {
            if (!m_loops || !m_decoder->seek(0))
            {
                return false;
            }
            atStart = true;
        }
    }
    return true;
}

bool SoundStream::read(std::span<f32> samples, u64& framesRead)
{
    const u64 count = samples.size() / m_channels;
    // Before m_written, which does not change any more after it.
    const bool ended = m_ended.load(std::memory_order_acquire);
    const u64 written = m_written.load(std::memory_order_acquire);
    const u64 from = m_read.load(std::memory_order_relaxed);
    const u64 ready = std::min(count, written - from);
    // Up to the end of the ring, then from its start.
    const u64 index = from % kRingFrames;
    const u64 straight = std::min(ready, kRingFrames - index);
    std::copy_n(m_ring.data() + index * m_channels, straight * m_channels, samples.data());
    std::copy_n(m_ring.data(), (ready - straight) * m_channels, samples.data() + straight * m_channels);
    m_read.store(from + ready, std::memory_order_release);
    framesRead = ready;
    if (ready == count)
    {
        return false;
    }
    if (ended)
    {
        return ready == 0;
    }
    std::ranges::fill(samples.subspan(ready * m_channels), 0.0f);
    framesRead = count;
    // Before the first piece nothing is late: the sound has not started yet.
    if (written > 0)
    {
        m_late.fetch_add(count - ready, std::memory_order_relaxed);
    }
    return false;
}

ma_result SoundStream::readSource(ma_data_source* source, void* frames, ma_uint64 count, ma_uint64* read)
{
    SoundStream& stream = *static_cast<Source*>(source)->stream;
    u64 framesRead = 0;
    const bool atEnd =
        stream.read(std::span(static_cast<f32*>(frames), count * stream.m_channels), framesRead);
    *read = framesRead;
    return atEnd ? MA_AT_END : MA_SUCCESS;
}

ma_result SoundStream::seekSource(ma_data_source*, ma_uint64)
{
    return MA_NOT_IMPLEMENTED; // it starts where it must, and goes around by itself
}

ma_result SoundStream::formatOfSource(ma_data_source* source, ma_format* format, ma_uint32* channels,
                                      ma_uint32* sampleRate, ma_channel* map, size_t mapCapacity)
{
    *format = ma_format_f32;
    *channels = static_cast<Source*>(source)->stream->m_channels;
    *sampleRate = kSampleRate;
    ma_channel_map_init_standard(ma_standard_channel_map_default, map, mapCapacity, *channels);
    return MA_SUCCESS;
}

} // namespace kay::audio
