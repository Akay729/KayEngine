// SPDX-License-Identifier: MIT
#include "kay/audio/SoundPlayer.h"

#include <algorithm>
#include <span>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::audio
{
namespace
{

// 60 dB below the loudest: quieter than this, nobody hears it under the rest.
constexpr f32 kSilence = 0.001f;
// What an instance needs more than another to take its voice, so that two that are nearly the same do not
// swap at every frame; and how much louder than kSilence a virtual one must be.
constexpr f32 kAdvantage = 1.25f;

[[nodiscard]] bool isAudible(f32 loudness, bool isReal)
{
    return loudness > (isReal ? kSilence : kSilence * kAdvantage);
}

} // namespace

SoundPlayer::SoundPlayer(Mixer& mixer, u64 seed) : m_mixer(mixer), m_random(seed) {}

SoundPlayer::~SoundPlayer()
{
    // With their voices.
    for (const Sound& sound : m_sounds)
    {
        m_mixer.removeSound(sound.handle);
    }
}

bool SoundPlayer::load(const io::FileSystem& files, std::string_view path)
{
    KAY_PROFILE_ZONE("Load sounds");
    const std::optional<std::string> text = files.readText(path);
    std::optional<std::vector<SoundEventDesc>> events = text ? parseSoundBank(*text, path) : std::nullopt;
    if (!events)
    {
        return false; // already logged why, here and below
    }
    // Everything is read before anything is added.
    struct ReadSound
    {
        std::string path;
        bool streams;
        // Of the two, the one that `streams` says.
        SoundData data;
        StreamedSound stream;
    };
    std::vector<ReadSound> read;
    bool valid = true;
    for (const SoundEventDesc& event : *events)
    {
        if (find(event.name))
        {
            logError("Sounds: {} has the event '{}', which another file has too", path, event.name);
            valid = false;
        }
        for (const std::string& sound : event.sounds)
        {
            const auto isSame = [&](const auto& other)
            {
                return other.path == sound && other.streams == event.streams;
            };
            if (std::ranges::any_of(m_sounds, isSame) || std::ranges::any_of(read, isSame))
            {
                continue;
            }
            std::optional<SoundData> data = event.streams ? SoundData{} : loadSound(files, sound);
            std::optional<StreamedSound> stream = event.streams ? loadStream(files, sound) : StreamedSound{};
            if (!data || !stream)
            {
                valid = false;
                continue;
            }
            read.push_back({sound, event.streams, std::move(*data), std::move(*stream)});
        }
    }
    if (!valid)
    {
        return false;
    }
    for (ReadSound& sound : read)
    {
        const u64 frames = sound.streams ? sound.stream.frameCount : sound.data.frameCount();
        const SoundHandle handle = sound.streams ? m_mixer.addStream(std::move(sound.stream))
                                                 : m_mixer.addSound(std::move(sound.data));
        m_sounds.push_back({std::move(sound.path), sound.streams, handle, frames});
    }
    for (SoundEventDesc& desc : *events)
    {
        Event& event = m_events.emplace_back();
        event.desc = std::move(desc);
        for (const std::string& sound : event.desc.sounds)
        {
            const auto found =
                std::ranges::find_if(m_sounds, [&](const Sound& other)
                                     { return other.path == sound && other.streams == event.desc.streams; });
            event.sounds.push_back(static_cast<u32>(found - m_sounds.begin()));
        }
    }
    return true;
}

std::optional<SoundEventId> SoundPlayer::find(std::string_view name) const
{
    const auto isNamed = [name](const Event& event)
    {
        return event.desc.name == name;
    };
    const auto found = std::ranges::find_if(m_events, isNamed);
    return found != m_events.end() ? std::optional(SoundEventId{static_cast<u32>(found - m_events.begin())})
                                   : std::nullopt;
}

const SoundEventDesc& SoundPlayer::event(SoundEventId event) const
{
    KAY_ASSERT_MSG(static_cast<usize>(event) < m_events.size(), "There is no such event");
    return m_events[static_cast<usize>(event)].desc;
}

SoundInstanceId SoundPlayer::play(SoundEventId id, const SoundPlayDesc& desc)
{
    KAY_ASSERT_MSG(static_cast<usize>(id) < m_events.size(), "There is no such event");
    Event& event = m_events[static_cast<usize>(id)];

    Instance instance;
    instance.active = true;
    instance.isNew = true;
    instance.event = id;
    if (event.desc.distance)
    {
        instance.position = desc.position;
    }
    // One of the others, when there are others.
    const auto count = static_cast<u32>(event.sounds.size());
    instance.sound = pick(event.lastPicked && count > 1 ? count - 1 : count);
    if (event.lastPicked && count > 1 && instance.sound >= *event.lastPicked)
    {
        ++instance.sound;
    }
    instance.pickedVolume = pick(event.desc.volume);
    instance.volume = desc.volume;
    instance.pitch = pick(event.desc.pitch) * desc.pitch;
    instance.loudness = loudnessOf(instance);
    if (!makeRoom(instance))
    {
        return {};
    }
    event.lastPicked = instance.sound;
    m_lastSerial = std::max(m_lastSerial + 1, 1u); // 0 is for none
    instance.serial = m_lastSerial;
    const auto free = std::ranges::find(m_instances, false, &Instance::active);
    *free = instance;
    return {static_cast<u32>(free - m_instances.begin()), instance.serial};
}

void SoundPlayer::stop(SoundInstanceId id)
{
    if (Instance* const instance = find(id))
    {
        end(m_mixer, *instance);
    }
}

void SoundPlayer::setPosition(SoundInstanceId id, const math::Vec3& position)
{
    if (Instance* const instance = find(id); instance != nullptr && descOf(*instance).distance)
    {
        instance->position = position;
    }
}

void SoundPlayer::setVolume(SoundInstanceId id, f32 volume)
{
    if (Instance* const instance = find(id))
    {
        instance->volume = volume;
    }
}

bool SoundPlayer::isPlaying(SoundInstanceId id) const
{
    return find(id) != nullptr;
}

void SoundPlayer::update()
{
    KAY_PROFILE_ZONE("Update sounds");
    const u64 now = m_mixer.time();
    m_orderCount = 0;
    u32 audible = 0;
    for (u32 slot = 0; slot < kMaxInstances; ++slot)
    {
        Instance& instance = m_instances[slot];
        if (!instance.active)
        {
            continue;
        }
        if (instance.isNew)
        {
            // Not when `play` was called: a slow frame in between would take its attack away.
            instance.isNew = false;
            instance.start = now;
        }
        else if (hasEnded(instance, now))
        {
            instance.active = false;
            continue;
        }
        instance.loudness = loudnessOf(instance);
        audible += isAudible(instance.loudness, instance.voice.isValid()) ? 1u : 0u;
        m_order[m_orderCount++] = slot;
    }
    const std::span order(m_order.data(), m_orderCount);
    std::ranges::sort(order, [this](u32 a, u32 b) { return mattersMore(m_instances[a], m_instances[b]); });
    m_realCount = std::min(audible, kMaxRealVoices);

    // Those that leave their voice go first.
    for (const u32 slot : order.subspan(m_realCount))
    {
        Instance& instance = m_instances[slot];
        m_mixer.stop(instance.voice);
        instance.voice = {};
    }
    for (const u32 slot : order.first(m_realCount))
    {
        Instance& instance = m_instances[slot];
        const f32 volume = voiceVolumeOf(instance);
        if (!instance.voice.isValid())
        {
            const SoundEventDesc& desc = descOf(instance);
            // None when too many are fading out: the next update tries again.
            instance.voice = m_mixer.play(soundOf(instance).handle, {.bus = desc.bus,
                                                                     .volume = volume,
                                                                     .pitch = instance.pitch,
                                                                     .loops = desc.loops,
                                                                     .startFrame = frameOf(instance, now),
                                                                     .direction = directionOf(instance)});
        }
        else
        {
            if (volume != instance.voiceVolume)
            {
                m_mixer.setVolume(instance.voice, volume);
            }
            if (const std::optional<math::Vec3> direction = directionOf(instance))
            {
                m_mixer.setDirection(instance.voice, *direction);
            }
        }
        instance.voiceVolume = volume;
    }
}

u32 SoundPlayer::instanceCount() const
{
    return static_cast<u32>(std::ranges::count(m_instances, true, &Instance::active));
}

void SoundPlayer::describe(std::vector<SoundInstanceInfo>& infos) const
{
    infos.clear();
    for (const u32 slot : std::span(m_order.data(), m_orderCount))
    {
        const Instance& instance = m_instances[slot];
        if (instance.active)
        {
            infos.push_back({{slot, instance.serial},
                             instance.event,
                             instance.sound,
                             instance.loudness,
                             !instance.voice.isValid()});
        }
    }
}

const SoundPlayer::Instance* SoundPlayer::find(SoundInstanceId id) const
{
    const Instance& instance = m_instances[id.slot % kMaxInstances];
    return id.isValid() && instance.active && instance.serial == id.serial ? &instance : nullptr;
}

SoundPlayer::Instance* SoundPlayer::find(SoundInstanceId id)
{
    return const_cast<Instance*>(std::as_const(*this).find(id));
}

const SoundEventDesc& SoundPlayer::descOf(const Instance& instance) const
{
    return m_events[static_cast<usize>(instance.event)].desc;
}

const SoundPlayer::Sound& SoundPlayer::soundOf(const Instance& instance) const
{
    return m_sounds[m_events[static_cast<usize>(instance.event)].sounds[instance.sound]];
}

std::optional<math::Vec3> SoundPlayer::directionOf(const Instance& instance) const
{
    const std::optional<SoundDistance>& distance = descOf(instance).distance;
    if (!distance)
    {
        return std::nullopt;
    }
    if (!instance.position)
    {
        return math::Vec3(0.0f);
    }
    // Within the nearest distance it is all around, the more the nearer: a sound that goes through who
    // listens does not jump from an ear to the other.
    const math::Vec3 way(m_earsFromWorld * math::Vec4(*instance.position, 1.0f));
    return way / std::max(glm::length(way), distance->nearest);
}

f32 SoundPlayer::voiceVolumeOf(const Instance& instance) const
{
    f32 volume = instance.pickedVolume * instance.volume;
    if (const std::optional<SoundDistance>& distance = descOf(instance).distance;
        distance && instance.position)
    {
        const math::Vec3 way(m_earsFromWorld * math::Vec4(*instance.position, 1.0f));
        volume *=
            distanceGain(distance->attenuation, distance->nearest, distance->farthest, glm::length(way));
    }
    return volume;
}

f32 SoundPlayer::loudnessOf(const Instance& instance) const
{
    const Bus bus = descOf(instance).bus;
    const f32 busVolume = bus != Bus::Main ? m_mixer.busVolume(bus) : 1.0f;
    return voiceVolumeOf(instance) * busVolume * m_mixer.busVolume(Bus::Main);
}

u64 SoundPlayer::frameOf(const Instance& instance, u64 now) const
{
    const auto frame =
        static_cast<u64>(static_cast<f64>(now - instance.start) * static_cast<f64>(instance.pitch));
    return descOf(instance).loops ? frame % soundOf(instance).frames : frame;
}

bool SoundPlayer::hasEnded(const Instance& instance, u64 now) const
{
    return instance.voice.isValid()
               ? !m_mixer.isPlaying(instance.voice)
               : !descOf(instance).loops && frameOf(instance, now) >= soundOf(instance).frames;
}

bool SoundPlayer::mattersMore(const Instance& a, const Instance& b) const
{
    const bool aReal = a.voice.isValid();
    const bool bReal = b.voice.isValid();
    if (isAudible(a.loudness, aReal) != isAudible(b.loudness, bReal))
    {
        return isAudible(a.loudness, aReal);
    }
    if (descOf(a).priority != descOf(b).priority)
    {
        return descOf(a).priority > descOf(b).priority;
    }
    return a.loudness * (aReal ? kAdvantage : 1.0f) > b.loudness * (bReal ? kAdvantage : 1.0f);
}

bool SoundPlayer::makeRoom(const Instance& candidate)
{
    // Those of the same event.
    const SoundEventDesc& desc = descOf(candidate);
    u32 same = 0;
    Instance* oldest = nullptr;
    Instance* quietest = nullptr;
    for (Instance& instance : m_instances)
    {
        if (!instance.active || instance.event != candidate.event)
        {
            continue;
        }
        ++same;
        if (oldest == nullptr || instance.serial < oldest->serial)
        {
            oldest = &instance;
        }
        if (quietest == nullptr || instance.loudness < quietest->loudness)
        {
            quietest = &instance;
        }
    }
    if (desc.maxInstances > 0 && same >= desc.maxInstances)
    {
        if (desc.whenFull == WhenFull::Refuse ||
            (desc.whenFull == WhenFull::StopQuietest && candidate.loudness < quietest->loudness))
        {
            return false;
        }
        end(m_mixer, desc.whenFull == WhenFull::StopOldest ? *oldest : *quietest);
        return true;
    }
    // Then all of them.
    if (std::ranges::find(m_instances, false, &Instance::active) != m_instances.end())
    {
        return true;
    }
    Instance& least = *std::ranges::max_element(m_instances, [this](const Instance& a, const Instance& b)
                                                { return mattersMore(a, b); });
    if (!mattersMore(candidate, least))
    {
        return false;
    }
    end(m_mixer, least);
    return true;
}

void SoundPlayer::end(Mixer& mixer, Instance& instance)
{
    mixer.stop(instance.voice);
    instance.voice = {};
    instance.active = false;
}

u32 SoundPlayer::pick(u32 count)
{
    // SplitMix64, whose upper bits are good enough for this.
    m_random += 0x9E37'79B9'7F4A'7C15ull;
    u64 bits = m_random;
    bits = (bits ^ (bits >> 30)) * 0xBF58'476D'1CE4'E5B9ull;
    bits = (bits ^ (bits >> 27)) * 0x94D0'49BB'1331'11EBull;
    bits ^= bits >> 31;
    return static_cast<u32>((bits >> 32) * count >> 32);
}

f32 SoundPlayer::pick(SoundRange range)
{
    constexpr u32 kSteps = 1u << 16;
    const f32 way = static_cast<f32>(pick(kSteps + 1)) / static_cast<f32>(kSteps);
    return range.minimum + (range.maximum - range.minimum) * way;
}

} // namespace kay::audio
