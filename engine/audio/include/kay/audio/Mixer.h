// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>

#include "kay/audio/Bus.h"
#include "kay/audio/SoundData.h"
#include "kay/core/Handle.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay
{
class JobSystem;
}

namespace kay::audio
{

using SoundHandle = Handle<struct SoundTag>;

// A sound while it is played; the default one is of none. It names nothing any more when the sound has ended.
struct VoiceId
{
    u32 slot = 0;
    u32 serial = 0; // 0 for none

    [[nodiscard]] constexpr bool isValid() const { return serial != 0; }
    friend constexpr bool operator==(VoiceId, VoiceId) = default;
};

struct PlayDesc
{
    Bus bus = Bus::Effects;
    f32 volume = 1.0f; // what the samples are multiplied by
    f32 pitch = 1.0f;  // twice as fast, and an octave higher, with 2
    bool loops = false;
    // The sample from which it starts, below the length of the sound. After the first one it fades in, in a
    // few milliseconds, so that it does not click.
    u64 startFrame = 0;
    // From where it comes, as who listens is turned: x is to the right, y up and -z ahead. Its length, up to
    // 1, is how much it comes from there: 0 is from everywhere, as a sound at one's own place. Without one,
    // its channels are heard as they are; with one, they are mixed together first.
    std::optional<math::Vec3> direction = std::nullopt;
};

struct MixerStatistics
{
    u32 voices = 0; // that are played
    u32 sounds = 0; // that it has, those that are decoded while they play included
    // The time that streamed sounds have been silent because a piece of them was late, in frames, since the
    // mixer was made.
    u64 lateFrames = 0;
    // The time that mixing takes, over the time that what it mixes lasts: 0.01 is 1% of a core. Of the last
    // second, and of its slowest call.
    f32 load = 0.0f;
    f32 worstLoad = 0.0f;
};

// Mixes the sounds that the game plays, in its buses, on miniaudio's engine. It has no thread and no device:
// who calls render gets the result, an Output (Output.h) for the loudspeakers, a test for itself.
//
//     std::optional<Mixer> mixer = Mixer::create();
//     const SoundHandle bell = mixer->addSound(*loadSound(files, "content:/sounds/bell.wav"));
//     const VoiceId voice = mixer->play(bell, {.volume = 0.5f});
//     // at each frame:
//     mixer->update();
//
// render runs on the thread of the audio, everything else on the main one, but for the streamed sounds, which
// jobs decode half a second ahead: without an `update` for longer than that, they break. The two never wait
// for each other for longer than a block takes to mix, and render allocates no memory and takes no lock.
//
// It always mixes kBlockFrames at a time, whatever render is asked for: an effect that wants blocks of one
// length, as Steam Audio does, can be put on the way from a voice to its bus.
class Mixer
{
public:
    static constexpr u32 kMaxVoices = 96;
    static constexpr u32 kBlockFrames = 512; // 10.7 ms
    static constexpr u32 kChannels = 2;      // left and right

    // nullopt (logged) when miniaudio does not start. `jobs` decodes the streamed sounds, and must live until
    // the last `update`; without it, `update` does.
    [[nodiscard]] static std::optional<Mixer> create(JobSystem* jobs = nullptr);
    ~Mixer();
    Mixer(Mixer&& other) noexcept;
    Mixer& operator=(Mixer&& other) noexcept;
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    // `sound` must not be empty (assert), here and below.
    [[nodiscard]] SoundHandle addSound(SoundData sound);
    // Each of its voices decodes it for itself, in 0.4 MiB, and starts when its first piece is ready.
    [[nodiscard]] SoundHandle addStream(StreamedSound sound);
    // Its voices end at once. A handle of a sound that is not there is ignored.
    void removeSound(SoundHandle sound);

    // From the next block on. No voice (isValid) when kMaxVoices are already played.
    VoiceId play(SoundHandle sound, const PlayDesc& desc = {});
    // It fades out in a few milliseconds, so that it does not click. A voice that has ended is ignored, here
    // and below.
    void stop(VoiceId voice);
    void setVolume(VoiceId voice, f32 volume);
    // Of a voice that has had one from the start (PlayDesc::direction); for the others nothing changes.
    void setDirection(VoiceId voice, const math::Vec3& direction);
    // False once it has ended, or has been stopped.
    [[nodiscard]] bool isPlaying(VoiceId voice) const;

    // What everything in the bus is multiplied by, 1 at first. It gets there in a few milliseconds.
    void setBusVolume(Bus bus, f32 volume);
    [[nodiscard]] f32 busVolume(Bus bus) const;

    // How loud the bus is, after its volume: the largest sample that has gone through it, which then falls
    // slowly, for a meter. As `update` left it.
    [[nodiscard]] f32 busLevel(Bus bus) const;

    // Once a frame: makes room for new voices where others have ended.
    void update();
    // How many frames it has mixed since it was made: the clock of what plays.
    [[nodiscard]] u64 time() const;

    // The next `frames.size() / kChannels` frames, left and right one after the other. What is louder than 1
    // stays so: the Output cuts it. On the thread of the audio.
    void render(std::span<f32> frames);

    [[nodiscard]] MixerStatistics statistics() const;
    // Of the sounds and of the voices.
    [[nodiscard]] u64 memoryBytes() const;

private:
    struct Impl;
    explicit Mixer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::audio
