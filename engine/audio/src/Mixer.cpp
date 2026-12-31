// SPDX-License-Identifier: MIT
#include "kay/audio/Mixer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <utility>

#include "Miniaudio.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"

namespace kay::audio
{
namespace
{

// The time that a volume takes to change, and a voice to stop: without it, the jump clicks.
constexpr u32 kSmoothFrames = kSampleRate / 100;
// For ma_sound_set_fade_in_pcm_frames.
constexpr f32 kFromCurrentVolume = -1.0f;
// What MixerStatistics::load is of.
constexpr u64 kStatisticsFrames = kSampleRate;

} // namespace

struct Mixer::Impl
{
    // miniaudio keeps the addresses of all of these: they never move.
    struct Voice
    {
        ma_sound sound;
        ma_audio_buffer_ref samples;
        SoundHandle data;
        u32 serial = 0;       // of the last one that was here
        bool taken = false;   // there is a sound here, played or about to be freed
        bool stopped = false; // by who plays: it is fading out
    };

    ma_engine engine;
    std::array<ma_sound_group, kBusCount> buses;
    std::array<Voice, kMaxVoices> voices;
    HandlePool<SoundData, SoundTag> sounds;
    std::array<f32, kBusCount> busVolumes{};
    u32 busCount = 0; // made so far, for a create that fails half way
    bool started = false;

    // Written by render: the time spent and the frames made since the last `update` that has taken them, and
    // the slowest call.
    std::atomic<u64> renderNanoseconds = 0;
    std::atomic<u64> renderedFrames = 0;
    std::atomic<f32> slowestLoad = 0.0f;
    // Of the last kStatisticsFrames, for `statistics`.
    f32 load = 0.0f;
    f32 worstLoad = 0.0f;

    Impl() = default;
    ~Impl()
    {
        for (Voice& voice : voices)
        {
            free(voice);
        }
        while (busCount > 0)
        {
            ma_sound_group_uninit(&buses[--busCount]);
        }
        if (started)
        {
            ma_engine_uninit(&engine);
        }
    }
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    [[nodiscard]] ma_result start()
    {
        ma_engine_config config = ma_engine_config_init();
        config.noDevice = MA_TRUE;
        config.channels = kChannels;
        config.sampleRate = kSampleRate;
        config.periodSizeInFrames = kBlockFrames;
        ma_result result = ma_engine_init(&config, &engine);
        started = result == MA_SUCCESS;
        for (; busCount < kBusCount && result == MA_SUCCESS; ++busCount)
        {
            ma_sound_group_config bus = ma_sound_group_config_init_2(&engine);
            bus.flags = MA_SOUND_FLAG_NO_PITCH | MA_SOUND_FLAG_NO_SPATIALIZATION;
            bus.pInitialAttachment = busCount > 0 ? &buses[static_cast<usize>(Bus::Main)] : nullptr;
            bus.volumeSmoothTimeInPCMFrames = kSmoothFrames;
            result = ma_sound_group_init_ex(&engine, &bus, &buses[busCount]);
            if (result != MA_SUCCESS)
            {
                break;
            }
            busVolumes[busCount] = 1.0f;
        }
        return result;
    }

    // Waits, if it must, until render has finished with it.
    static void free(Voice& voice)
    {
        if (voice.taken)
        {
            ma_sound_uninit(&voice.sound);
            ma_audio_buffer_ref_uninit(&voice.samples);
            voice.taken = false;
        }
    }

    [[nodiscard]] static bool hasEnded(const Voice& voice)
    {
        return ma_sound_at_end(&voice.sound) == MA_TRUE ||
               (voice.stopped && ma_sound_is_playing(&voice.sound) == MA_FALSE);
    }

    [[nodiscard]] Voice* find(VoiceId id)
    {
        Voice& voice = voices[id.slot % kMaxVoices];
        return id.isValid() && voice.taken && voice.serial == id.serial ? &voice : nullptr;
    }
};

std::optional<Mixer> Mixer::create()
{
    auto impl = std::make_unique<Impl>();
    if (const ma_result result = impl->start(); result != MA_SUCCESS)
    {
        logError("The audio mixer did not start: {}", ma_result_description(result));
        return std::nullopt;
    }
    return Mixer(std::move(impl));
}

Mixer::Mixer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
Mixer::~Mixer() = default;
Mixer::Mixer(Mixer&& other) noexcept = default;
Mixer& Mixer::operator=(Mixer&& other) noexcept = default;

SoundHandle Mixer::addSound(SoundData sound)
{
    KAY_ASSERT_MSG(!sound.samples.empty() && sound.samples.size() % sound.channels == 0 &&
                       (sound.channels == 1 || sound.channels == 2),
                   "This is not a sound");
    return m_impl->sounds.emplace(std::move(sound));
}

void Mixer::removeSound(SoundHandle sound)
{
    if (m_impl->sounds.get(sound) == nullptr)
    {
        return;
    }
    for (Impl::Voice& voice : m_impl->voices)
    {
        if (voice.taken && voice.data == sound)
        {
            Impl::free(voice);
        }
    }
    m_impl->sounds.remove(sound);
}

VoiceId Mixer::play(SoundHandle sound, const PlayDesc& desc)
{
    const SoundData* const data = m_impl->sounds.get(sound);
    KAY_ASSERT_MSG(data != nullptr, "This sound is not there any more");
    const auto free = std::ranges::find(m_impl->voices, false, &Impl::Voice::taken);
    if (free == m_impl->voices.end())
    {
        return {};
    }
    Impl::Voice& voice = *free;
    ma_result result = ma_audio_buffer_ref_init(ma_format_s16, data->channels, data->samples.data(),
                                                data->frameCount(), &voice.samples);
    voice.samples.sampleRate = kSampleRate; // the function above does not ask for it
    if (result == MA_SUCCESS)
    {
        ma_sound_config config = ma_sound_config_init_2(&m_impl->engine);
        config.pDataSource = &voice.samples;
        config.pInitialAttachment = &m_impl->buses[static_cast<usize>(desc.bus)];
        config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
        if (desc.loops)
        {
            config.flags |= MA_SOUND_FLAG_LOOPING;
        }
        if (desc.pitch == 1.0f)
        {
            config.flags |= MA_SOUND_FLAG_NO_PITCH; // it would resample all the same, and be a sample late
        }
        result = ma_sound_init_ex(&m_impl->engine, &config, &voice.sound);
    }
    if (result != MA_SUCCESS)
    {
        logError("A sound did not start: {}", ma_result_description(result));
        return {};
    }
    voice.data = sound;
    voice.taken = true;
    voice.stopped = false;
    // 0 is for no voice.
    voice.serial = std::max(voice.serial + 1, 1u);
    // Its volume is a fade, and not ma_sound_set_volume: smoothed, that starts from 1 whatever it is told.
    ma_sound_set_fade_in_pcm_frames(&voice.sound, desc.volume, desc.volume, 0);
    ma_sound_set_pitch(&voice.sound, desc.pitch); // ignored with the flag above
    ma_sound_start(&voice.sound);
    return {static_cast<u32>(free - m_impl->voices.begin()), voice.serial};
}

void Mixer::stop(VoiceId id)
{
    Impl::Voice* const voice = m_impl->find(id);
    if (voice != nullptr && !voice->stopped)
    {
        voice->stopped = true;
        ma_sound_stop_with_fade_in_pcm_frames(&voice->sound, kSmoothFrames);
    }
}

void Mixer::setVolume(VoiceId id, f32 volume)
{
    // Not while it fades out.
    if (Impl::Voice* const voice = m_impl->find(id); voice != nullptr && !voice->stopped)
    {
        ma_sound_set_fade_in_pcm_frames(&voice->sound, kFromCurrentVolume, volume, kSmoothFrames);
    }
}

bool Mixer::isPlaying(VoiceId id) const
{
    const Impl::Voice* const voice = m_impl->find(id);
    return voice != nullptr && !voice->stopped && !Impl::hasEnded(*voice);
}

void Mixer::setBusVolume(Bus bus, f32 volume)
{
    const auto index = static_cast<usize>(bus);
    if (m_impl->busVolumes[index] != volume)
    {
        m_impl->busVolumes[index] = volume;
        ma_sound_group_set_volume(&m_impl->buses[index], volume);
    }
}

f32 Mixer::busVolume(Bus bus) const
{
    return m_impl->busVolumes[static_cast<usize>(bus)];
}

void Mixer::update()
{
    for (Impl::Voice& voice : m_impl->voices)
    {
        if (voice.taken && Impl::hasEnded(voice))
        {
            Impl::free(voice);
        }
    }
    if (m_impl->renderedFrames.load(std::memory_order_acquire) >= kStatisticsFrames)
    {
        // A call of render between one line and the next moves a little of its time to the next second.
        const u64 frames = m_impl->renderedFrames.exchange(0, std::memory_order_relaxed);
        const u64 nanoseconds = m_impl->renderNanoseconds.exchange(0, std::memory_order_relaxed);
        m_impl->worstLoad = m_impl->slowestLoad.exchange(0.0f, std::memory_order_relaxed);
        m_impl->load =
            static_cast<f32>(static_cast<f64>(nanoseconds) * 1e-9 * kSampleRate / static_cast<f64>(frames));
    }
}

void Mixer::render(std::span<f32> frames)
{
    KAY_PROFILE_ZONE("Mix audio");
    KAY_ASSERT_MSG(frames.size() % kChannels == 0, "A frame is a sample of each channel");
    const Stopwatch stopwatch;
    const u64 count = frames.size() / kChannels;
    // It fills with silence what it cannot make.
    ma_engine_read_pcm_frames(&m_impl->engine, frames.data(), count, nullptr);

    if (count > 0)
    {
        const u64 nanoseconds = stopwatch.elapsedNanoseconds();
        const f32 load =
            static_cast<f32>(static_cast<f64>(nanoseconds) * 1e-9 * kSampleRate / static_cast<f64>(count));
        // Only this thread makes it larger; `update` may put it at 0 in between, and lose one call.
        if (load > m_impl->slowestLoad.load(std::memory_order_relaxed))
        {
            m_impl->slowestLoad.store(load, std::memory_order_relaxed);
        }
        m_impl->renderNanoseconds.fetch_add(nanoseconds, std::memory_order_relaxed);
        m_impl->renderedFrames.fetch_add(count, std::memory_order_release);
    }
}

MixerStatistics Mixer::statistics() const
{
    MixerStatistics statistics;
    statistics.voices = static_cast<u32>(std::ranges::count(m_impl->voices, true, &Impl::Voice::taken));
    statistics.sounds = m_impl->sounds.size();
    statistics.load = m_impl->load;
    statistics.worstLoad = m_impl->worstLoad;
    return statistics;
}

u64 Mixer::memoryBytes() const
{
    u64 bytes = sizeof(Impl) + m_impl->sounds.heapBytes();
    m_impl->sounds.forEach([&bytes](SoundHandle, const SoundData& sound)
                           { bytes += heapBytes(sound.samples); });
    return bytes;
}

} // namespace kay::audio
