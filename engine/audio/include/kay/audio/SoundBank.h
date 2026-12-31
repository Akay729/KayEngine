// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/audio/Bus.h"
#include "kay/core/Types.h"

namespace kay::audio
{

// How a sound gets quieter from its nearest distance, up to which it is as loud as it gets, to its farthest,
// from which it is not heard.
enum class Attenuation : u8
{
    Natural, // half as loud at twice the distance, as in the open air, and nothing at the end
    Linear,  // for what must be heard well up to its end
};
inline constexpr std::array kAttenuations{Attenuation::Natural, Attenuation::Linear};

// "Natural", "Linear".
[[nodiscard]] std::string_view toString(Attenuation attenuation);

// What a sound is multiplied by at `distance`, from 0 to 1. `nearest` is above 0 and below `farthest`.
[[nodiscard]] f32 distanceGain(Attenuation attenuation, f32 nearest, f32 farthest, f32 distance);

// What happens to an event that starts when as many of it as it allows are playing.
enum class WhenFull : u8
{
    StopOldest,
    StopQuietest, // which can be the new one: then it does not start
    Refuse,       // the new one does not start
};
inline constexpr std::array kWhenFull{WhenFull::StopOldest, WhenFull::StopQuietest, WhenFull::Refuse};

// "Stop oldest", "Stop quietest", "Refuse".
[[nodiscard]] std::string_view toString(WhenFull whenFull);

// Two ends, included: a number between them is picked each time.
struct SoundRange
{
    f32 minimum = 1.0f;
    f32 maximum = 1.0f;

    friend constexpr bool operator==(SoundRange, SoundRange) = default;
};

// Where a sound with a place is heard, in meters.
struct SoundDistance
{
    f32 nearest = 1.0f;
    f32 farthest = 20.0f;
    Attenuation attenuation = Attenuation::Natural;
};

// Something that the game can play: not a file, but what it stands for.
struct SoundEventDesc
{
    static constexpr u32 kMaxPriority = 100;

    std::string name; // "Footstep.Concrete"
    // The files, WAV or Ogg Vorbis, one of which is picked each time, and never the same twice in a row:
    // logical paths, such as "content:/sounds/knock_1.wav".
    std::vector<std::string> sounds;
    SoundRange volume;
    SoundRange pitch;
    Bus bus = Bus::Effects;
    u32 priority = 50;    // who is heard when there are too many: up to kMaxPriority
    u32 maxInstances = 0; // that play together; 0 for no limit
    WhenFull whenFull = WhenFull::StopOldest;
    std::optional<SoundDistance> distance; // without it, it is as loud everywhere
    bool loops = false;
    // Decoded while it plays (StreamedSound), and not kept in memory: for music, and for what lasts more than
    // kMaxSoundSeconds.
    bool streams = false;
};

// The end of the name of a file of events, for kay-cook.
inline constexpr std::string_view kSoundBankSuffix = ".sounds.json";

// Reads a file of events, whose logical path is `path`:
//
//     {
//         "version": 1,
//         "events": {
//             "Footstep.Concrete": {
//                 "sounds": ["concrete_1.wav", "concrete_2.wav"],
//                 "volume": [0.8, 1.0],
//                 "pitch": [0.95, 1.05],
//                 "bus": "effects",
//                 "priority": 40,
//                 "maxInstances": 4,
//                 "whenFull": "stop-oldest",
//                 "distance": [1, 20],
//                 "attenuation": "natural",
//                 "loops": false,
//                 "streams": false
//             }
//         }
//     }
//
// Only "sounds" must be there, with paths from the folder of the file; the rest is as in SoundEventDesc. A
// range can be one number. nullopt when something is wrong, each mistake logged with the event it is in.
[[nodiscard]] std::optional<std::vector<SoundEventDesc>> parseSoundBank(std::string_view text,
                                                                        std::string_view path);

} // namespace kay::audio
