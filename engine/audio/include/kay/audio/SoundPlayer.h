// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kay/audio/Mixer.h"
#include "kay/audio/SoundBank.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::io
{
class FileSystem;
}

namespace kay::audio
{

// An event of a SoundPlayer: its place among them.
enum class SoundEventId : u32
{
};

// An event while it plays; the default one is of none. It names nothing any more when it has ended.
struct SoundInstanceId
{
    u32 slot = 0;
    u32 serial = 0; // 0 for none

    [[nodiscard]] constexpr bool isValid() const { return serial != 0; }
    friend constexpr bool operator==(SoundInstanceId, SoundInstanceId) = default;
};

// What makes this time different from the others.
struct SoundPlayDesc
{
    // In the world, in meters. Without one, or for an event without distances, it is as loud everywhere.
    std::optional<math::Vec3> position = std::nullopt;
    // They multiply what is picked for the event: how hard a hit was, how fast somebody walks.
    f32 volume = 1.0f;
    f32 pitch = 1.0f;
};

// For who looks at what plays.
struct SoundInstanceInfo
{
    SoundInstanceId id;
    SoundEventId event{};
    u32 sound = 0;         // which of the event's
    f32 loudness = 0.0f;   // what reaches the ear: with the distance and the volumes of the buses
    bool isVirtual = true; // not mixed
};

// Plays the events of one or more files (SoundBank.h) with a Mixer: picks among their sounds, keeps to their
// limits, and decides who is heard.
//
//     SoundPlayer player(mixer);
//     if (!player.load(files, "content:/sounds/game.sounds.json")) { ... }
//     const std::optional<SoundEventId> hit = player.find("Hit.Wood"); // once
//     player.play(*hit, {.position = where, .volume = 0.5f});
//     // at each frame:
//     player.setListener(camera.viewMatrix());
//     player.update();
//     mixer.update();
//
// An instance is virtual while it cannot be heard, because it is far, its bus is silent, or too many others
// matter more. It costs next to nothing: only the time goes on, and when it can be heard again it goes on
// from where it would be. Who matters more has the higher priority; with the same one, who is louder.
//
// Main thread only. In a frame it allocates nothing, but for what the Mixer needs for a new voice.
class SoundPlayer
{
public:
    static constexpr u32 kMaxInstances = 256;
    // The other voices of the Mixer are for those that fade out, and for who plays without an event.
    static constexpr u32 kMaxRealVoices = 64;
    static_assert(kMaxRealVoices < Mixer::kMaxVoices);

    // `mixer` must outlive it, and not be moved meanwhile. With the same `seed` it picks the same sounds.
    explicit SoundPlayer(Mixer& mixer, u64 seed = 1);
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    // Adds the events of the file at `path`, and reads their sounds. False (logged) when one of them is wrong
    // or has the name of another: then it adds none.
    [[nodiscard]] bool load(const io::FileSystem& files, std::string_view path);
    // nullopt when there is no event with this name.
    [[nodiscard]] std::optional<SoundEventId> find(std::string_view name) const;
    [[nodiscard]] u32 eventCount() const { return static_cast<u32>(m_events.size()); }
    [[nodiscard]] const SoundEventDesc& event(SoundEventId event) const;

    // Heard from the next `update` on. No instance (isValid) when the limits of the event, or kMaxInstances,
    // refuse it.
    SoundInstanceId play(SoundEventId event, const SoundPlayDesc& desc = {});
    // It fades out in a few milliseconds. An instance that has ended is ignored, here and below.
    void stop(SoundInstanceId instance);
    void setPosition(SoundInstanceId instance, const math::Vec3& position);
    // In place of SoundPlayDesc::volume.
    void setVolume(SoundInstanceId instance, f32 volume);
    [[nodiscard]] bool isPlaying(SoundInstanceId instance) const;

    // Where one hears from, and how one is turned: from the world to the space of who listens, who looks
    // along -z with +x to the right. It is the view matrix of the camera (scene::Camera::viewMatrix).
    void setListener(const math::Mat4& earsFromWorld) { m_earsFromWorld = earsFromWorld; }
    // Once a frame: decides who is real and who is virtual, and how loud.
    void update();

    // Of the last `update`.
    [[nodiscard]] u32 realCount() const { return m_realCount; }
    // The instances now, the real ones and the virtual ones.
    [[nodiscard]] u32 instanceCount() const;
    // Fills `infos`, the caller's working memory, with the instances as `update` left them, in the order in
    // which they matter.
    void describe(std::vector<SoundInstanceInfo>& infos) const;

private:
    struct Sound
    {
        std::string path;
        bool streams = false; // the same file can be here twice, once for each
        SoundHandle handle;
        u64 frames = 0;
    };
    struct Event
    {
        SoundEventDesc desc;
        std::vector<u32> sounds;       // in m_sounds, one for each of desc.sounds
        std::optional<u32> lastPicked; // in `sounds`
    };
    struct Instance
    {
        u32 serial = 0; // the later it started, the larger
        bool active = false;
        bool isNew = false; // no update has seen it
        SoundEventId event{};
        u32 sound = 0; // in Event::sounds
        std::optional<math::Vec3> position;
        f32 pickedVolume = 1.0f;
        f32 volume = 1.0f; // SoundPlayDesc::volume
        f32 pitch = 1.0f;
        u64 start = 0;          // Mixer::time when its first sample was heard, or would have been
        VoiceId voice;          // none while it is virtual
        f32 voiceVolume = 0.0f; // the one that the voice has
        f32 loudness = 0.0f;
    };

    [[nodiscard]] Instance* find(SoundInstanceId id);
    [[nodiscard]] const Instance* find(SoundInstanceId id) const;
    [[nodiscard]] const SoundEventDesc& descOf(const Instance& instance) const;
    [[nodiscard]] const Sound& soundOf(const Instance& instance) const;
    // PlayDesc::direction of its voice: none for an event without distances.
    [[nodiscard]] std::optional<math::Vec3> directionOf(const Instance& instance) const;
    // What multiplies the samples of its voice, and what then reaches the ear.
    [[nodiscard]] f32 voiceVolumeOf(const Instance& instance) const;
    [[nodiscard]] f32 loudnessOf(const Instance& instance) const;
    // The sample of its sound where it is, or would be; beyond its end, for one that does not loop.
    [[nodiscard]] u64 frameOf(const Instance& instance, u64 now) const;
    [[nodiscard]] bool hasEnded(const Instance& instance, u64 now) const;
    // Whether `a` is heard rather than `b`.
    [[nodiscard]] bool mattersMore(const Instance& a, const Instance& b) const;
    // Ends an instance to make room for `candidate`, first among those of its event and then among all; false
    // when it is `candidate` that must stay out.
    [[nodiscard]] bool makeRoom(const Instance& candidate);
    static void end(Mixer& mixer, Instance& instance);
    // A number from 0 to `count` - 1, and one in `range`.
    [[nodiscard]] u32 pick(u32 count);
    [[nodiscard]] f32 pick(SoundRange range);

    Mixer& m_mixer;
    u64 m_random; // the state of the generator
    u32 m_lastSerial = 0;
    std::vector<Sound> m_sounds;
    std::vector<Event> m_events;
    std::array<Instance, kMaxInstances> m_instances;
    math::Mat4 m_earsFromWorld{1.0f};
    // The active instances at the last update, those that matter more first: the first m_realCount are heard.
    std::array<u32, kMaxInstances> m_order{};
    u32 m_orderCount = 0;
    u32 m_realCount = 0;
};

} // namespace kay::audio
