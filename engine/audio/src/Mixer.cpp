// SPDX-License-Identifier: MIT
#include "kay/audio/Mixer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <span>
#include <utility>

#include "Miniaudio.h"
#include "SoundStream.h"
#include "Spatializer.h"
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
// How long a bus takes to look 1/e as loud, after a peak.
constexpr f32 kLevelSeconds = 0.2f;

// Sees what goes through a bus without changing it. miniaudio wants the node first.
struct LevelMeter
{
    ma_node_base node;
    std::atomic<f32> peak = 0.0f; // since who reads it has put it back to 0
};

void measureLevel(ma_node* node, const float** input, ma_uint32* inputFrames, float**, ma_uint32*)
{
    auto& meter = *static_cast<LevelMeter*>(node);
    f32 peak = 0.0f;
    for (const f32 sample : std::span(input[0], usize{*inputFrames} * Mixer::kChannels))
    {
        peak = std::max(peak, std::abs(sample));
    }
    // `update` may put it at 0 in between, and lose one block.
    if (peak > meter.peak.load(std::memory_order_relaxed))
    {
        meter.peak.store(peak, std::memory_order_relaxed);
    }
}

constexpr ma_node_vtable kLevelMeterTable{&measureLevel, nullptr, 1, 1, MA_NODE_FLAG_PASSTHROUGH};

} // namespace

struct Mixer::Impl
{
    // Of the two, the one that has something in it.
    struct Sound
    {
        SoundData data;
        StreamedSound stream;

        [[nodiscard]] bool isStreamed() const { return !stream.file.empty(); }
        [[nodiscard]] u64 frameCount() const { return isStreamed() ? stream.frameCount : data.frameCount(); }
    };

    // miniaudio keeps the addresses of all of these: they never move.
    struct Voice
    {
        ma_sound sound;
        ma_audio_buffer_ref samples;         // of a sound in memory
        std::unique_ptr<SoundStream> stream; // the others have this instead
        Spatializer spatializer;             // between the sound and its bus, for one with a direction
        SoundHandle data;
        u32 serial = 0;       // of the last one that was here
        bool taken = false;   // there is a sound here, played or about to be freed
        bool stopped = false; // by who plays: it is fading out
        bool placed = false;  // it goes through the spatializer
    };

    ma_engine engine;
    std::array<ma_sound_group, kBusCount> buses;
    // The one of a bus is between it and Main; the one of Main, between it and who listens.
    std::array<LevelMeter, kBusCount> meters;
    std::array<Voice, kMaxVoices> voices;
    HandlePool<Sound, SoundTag> sounds;
    JobSystem* jobs = nullptr;
    u64 lateFrames = 0;
    std::array<f32, kBusCount> busVolumes{};
    std::array<f32, kBusCount> busLevels{};
    u64 levelTime = 0; // when they were last updated
    // Made so far, for a create that fails half way.
    u32 meterCount = 0;
    u32 busCount = 0;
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
        while (meterCount > 0)
        {
            ma_node_uninit(&meters[--meterCount].node, nullptr);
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
        for (u32 i = 0; i < kBusCount && result == MA_SUCCESS; ++i)
        {
            result = addBus(i);
        }
        for (u32 i = 0; i < kMaxVoices && result == MA_SUCCESS; ++i)
        {
            result = voices[i].spatializer.create(*ma_engine_get_node_graph(&engine));
        }
        return result;
    }

    // Main first: the others end in it.
    [[nodiscard]] ma_result addBus(u32 index)
    {
        constexpr ma_uint32 kNodeChannels = kChannels;
        ma_node_config meter = ma_node_config_init();
        meter.vtable = &kLevelMeterTable;
        meter.pInputChannels = &kNodeChannels;
        meter.pOutputChannels = &kNodeChannels;
        ma_node_graph* const graph = ma_engine_get_node_graph(&engine);
        ma_result result = ma_node_init(graph, &meter, nullptr, &meters[index].node);
        if (result != MA_SUCCESS)
        {
            return result;
        }
        ++meterCount;
        ma_node* const next =
            index > 0 ? &buses[static_cast<usize>(Bus::Main)] : ma_node_graph_get_endpoint(graph);
        result = ma_node_attach_output_bus(&meters[index].node, 0, next, 0);
        if (result != MA_SUCCESS)
        {
            return result;
        }
        ma_sound_group_config bus = ma_sound_group_config_init_2(&engine);
        bus.flags = MA_SOUND_FLAG_NO_PITCH | MA_SOUND_FLAG_NO_SPATIALIZATION;
        bus.pInitialAttachment = &meters[index].node;
        bus.volumeSmoothTimeInPCMFrames = kSmoothFrames;
        result = ma_sound_group_init_ex(&engine, &bus, &buses[index]);
        if (result == MA_SUCCESS)
        {
            ++busCount;
            busVolumes[index] = 1.0f;
        }
        return result;
    }

    // What the voice will read, from `desc.startFrame`; null (with why in `result`) when there is none.
    [[nodiscard]] static ma_data_source* openSource(Voice& voice, const Sound& sound, const PlayDesc& desc,
                                                    ma_result& result)
    {
        if (sound.isStreamed())
        {
            voice.stream = std::make_unique<SoundStream>(sound.stream, desc.startFrame, desc.loops);
            result = MA_SUCCESS;
            return voice.stream->source();
        }
        const SoundData& data = sound.data;
        result = ma_audio_buffer_ref_init(ma_format_s16, data.channels, data.samples.data(),
                                          data.frameCount(), &voice.samples);
        voice.samples.sampleRate = kSampleRate; // the function above does not ask for it
        if (result == MA_SUCCESS)
        {
            result = ma_audio_buffer_ref_seek_to_pcm_frame(&voice.samples, desc.startFrame);
        }
        return result == MA_SUCCESS ? &voice.samples : nullptr;
    }
    static void releaseSource(Voice& voice)
    {
        if (!voice.stream)
        {
            ma_audio_buffer_ref_uninit(&voice.samples);
        }
        voice.stream.reset();
    }

    // Waits, if it must, until render has finished with it.
    static void free(Voice& voice)
    {
        if (voice.taken)
        {
            ma_sound_uninit(&voice.sound);
            releaseSource(voice);
            if (voice.placed)
            {
                voice.spatializer.disconnect();
            }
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

std::optional<Mixer> Mixer::create(JobSystem* jobs)
{
    auto impl = std::make_unique<Impl>();
    impl->jobs = jobs;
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
    return m_impl->sounds.emplace(Impl::Sound{std::move(sound), {}});
}

SoundHandle Mixer::addStream(StreamedSound sound)
{
    KAY_ASSERT_MSG(!sound.file.empty() && sound.frameCount > 0 &&
                       (sound.channels == 1 || sound.channels == 2),
                   "This is not a sound");
    return m_impl->sounds.emplace(Impl::Sound{{}, std::move(sound)});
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
    const Impl::Sound* const data = m_impl->sounds.get(sound);
    KAY_ASSERT_MSG(data != nullptr, "This sound is not there any more");
    KAY_ASSERT_MSG(desc.startFrame < data->frameCount(), "It would start after its end");
    const auto free = std::ranges::find(m_impl->voices, false, &Impl::Voice::taken);
    if (free == m_impl->voices.end())
    {
        return {};
    }
    Impl::Voice& voice = *free;
    ma_result result = MA_SUCCESS;
    ma_data_source* const source = Impl::openSource(voice, *data, desc, result);
    ma_node* next = &m_impl->buses[static_cast<usize>(desc.bus)];
    voice.placed = result == MA_SUCCESS && desc.direction.has_value();
    if (voice.placed)
    {
        result = voice.spatializer.connect(next, *desc.direction);
        next = voice.spatializer.node();
    }
    if (result == MA_SUCCESS)
    {
        ma_sound_config config = ma_sound_config_init_2(&m_impl->engine);
        config.pDataSource = source;
        config.pInitialAttachment = next;
        config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
        if (desc.loops && !data->isStreamed()) // a stream goes around by itself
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
        if (voice.placed)
        {
            voice.spatializer.disconnect();
        }
        Impl::releaseSource(voice);
        logError("A sound did not start: {}", ma_result_description(result));
        return {};
    }
    voice.data = sound;
    voice.taken = true;
    voice.stopped = false;
    // 0 is for no voice.
    voice.serial = std::max(voice.serial + 1, 1u);
    // Its volume is a fade, and not ma_sound_set_volume: smoothed, that starts from 1 whatever it is told.
    const bool fadesIn = desc.startFrame > 0;
    ma_sound_set_fade_in_pcm_frames(&voice.sound, fadesIn ? 0.0f : desc.volume, desc.volume,
                                    fadesIn ? kSmoothFrames : 0);
    ma_sound_set_pitch(&voice.sound, desc.pitch); // ignored with the flag above
    if (voice.stream)
    {
        voice.stream->update(m_impl->jobs);
    }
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

void Mixer::setDirection(VoiceId id, const math::Vec3& direction)
{
    if (Impl::Voice* const voice = m_impl->find(id); voice != nullptr && voice->placed)
    {
        voice->spatializer.setDirection(direction);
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

f32 Mixer::busLevel(Bus bus) const
{
    return m_impl->busLevels[static_cast<usize>(bus)];
}

u64 Mixer::time() const
{
    return ma_engine_get_time_in_pcm_frames(&m_impl->engine);
}

void Mixer::update()
{
    for (Impl::Voice& voice : m_impl->voices)
    {
        if (voice.taken && voice.stream)
        {
            m_impl->lateFrames += voice.stream->takeLateFrames();
            if (!voice.stopped)
            {
                voice.stream->update(m_impl->jobs);
            }
        }
        if (voice.taken && Impl::hasEnded(voice))
        {
            Impl::free(voice);
        }
    }
    // By the clock of the sound: between two blocks nothing falls.
    const u64 now = time();
    const f32 seconds = static_cast<f32>(now - m_impl->levelTime) / static_cast<f32>(kSampleRate);
    const f32 fall = std::exp(-seconds / kLevelSeconds);
    m_impl->levelTime = now;
    for (usize i = 0; i < kBusCount; ++i)
    {
        const f32 peak = m_impl->meters[i].peak.exchange(0.0f, std::memory_order_relaxed);
        m_impl->busLevels[i] = std::max(peak, m_impl->busLevels[i] * fall);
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
    statistics.lateFrames = m_impl->lateFrames;
    statistics.load = m_impl->load;
    statistics.worstLoad = m_impl->worstLoad;
    return statistics;
}

u64 Mixer::memoryBytes() const
{
    u64 bytes = sizeof(Impl) + m_impl->sounds.heapBytes();
    m_impl->sounds.forEach([&bytes](SoundHandle, const Impl::Sound& sound)
                           { bytes += heapBytes(sound.data.samples) + heapBytes(sound.stream.file); });
    for (const Impl::Voice& voice : m_impl->voices)
    {
        bytes += voice.stream ? sizeof(SoundStream) + voice.stream->heapBytes() : 0;
    }
    return bytes;
}

} // namespace kay::audio
