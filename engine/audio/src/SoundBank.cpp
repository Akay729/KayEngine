// SPDX-License-Identifier: MIT
#include "kay/audio/SoundBank.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "kay/core/CVar.h"
#include "kay/core/Log.h"
#include "kay/io/Json.h"

namespace kay::audio
{
namespace
{

using io::Json;
using io::JsonMember;

constexpr i64 kVersion = 1;
constexpr f64 kMaxVolume = 4.0;
constexpr f64 kMinPitch = 0.25;
constexpr f64 kMaxPitch = 4.0;
constexpr f64 kMinDistance = 0.01;
constexpr f64 kMaxDistance = 10'000.0;

// One number from `minimum` to `maximum`, or two in order.
[[nodiscard]] std::optional<SoundRange> parseRange(const Json& value, f64 minimum, f64 maximum)
{
    std::optional<f64> first = value.toReal();
    std::optional<f64> last = first;
    if (value.elements().size() == 2)
    {
        first = value.elements()[0].toReal();
        last = value.elements()[1].toReal();
    }
    if (!first || !last || !(*first >= minimum && *first <= *last && *last <= maximum))
    {
        return std::nullopt;
    }
    return SoundRange{static_cast<f32>(*first), static_cast<f32>(*last)};
}

[[nodiscard]] std::optional<u32> parseCount(const Json& value, i64 maximum)
{
    const std::optional<i64> count = value.toInteger();
    return count && *count >= 0 && *count <= maximum ? std::optional(static_cast<u32>(*count)) : std::nullopt;
}

// One of `values`, by its name as cvarValueName writes it: "stop-oldest".
template <typename Enum, usize Count>
[[nodiscard]] std::optional<Enum> parseEnum(const Json& value, const std::array<Enum, Count>& values)
{
    const std::string* const text = value.string();
    const auto found =
        std::ranges::find_if(values, [text](Enum candidate)
                             { return text != nullptr && *text == cvarValueName(toString(candidate)); });
    return found != values.end() ? std::optional(*found) : std::nullopt;
}

// Puts `parsed` into `target`; false when it is empty.
template <typename T>
[[nodiscard]] bool assign(const std::optional<T>& parsed, T& target)
{
    if (parsed)
    {
        target = *parsed;
    }
    return parsed.has_value();
}

// The paths in `list`, from `folder`; empty when one is not a path.
[[nodiscard]] std::vector<std::string> parseSounds(const Json& list, std::string_view folder)
{
    std::vector<std::string> sounds;
    for (const Json& element : list.elements())
    {
        const std::string* const name = element.string();
        if (name == nullptr || name->empty())
        {
            return {};
        }
        sounds.push_back(std::format("{}{}", folder, *name));
    }
    return sounds;
}

// What one member of an event says, into `event`; what it must be when it is not that, and empty when it is.
[[nodiscard]] std::string_view parseMember(const JsonMember& member, std::string_view folder,
                                           SoundEventDesc& event)
{
    const auto& [name, value] = member;
    if (name == "sounds")
    {
        event.sounds = parseSounds(value, folder);
        return !event.sounds.empty() ? "" : "a list of files";
    }
    if (name == "volume")
    {
        return assign(parseRange(value, 0.0, kMaxVolume), event.volume)
                   ? ""
                   : "a number from 0 to 4, or two in order";
    }
    if (name == "pitch")
    {
        return assign(parseRange(value, kMinPitch, kMaxPitch), event.pitch)
                   ? ""
                   : "a number from 0.25 to 4, or two in order";
    }
    if (name == "bus")
    {
        return assign(parseEnum(value, kBuses), event.bus)
                   ? ""
                   : "one of main, effects, music, voices, interface, ambience";
    }
    if (name == "priority")
    {
        return assign(parseCount(value, SoundEventDesc::kMaxPriority), event.priority)
                   ? ""
                   : "a whole number from 0 to 100";
    }
    if (name == "maxInstances")
    {
        return assign(parseCount(value, 1000), event.maxInstances) ? "" : "a whole number from 0 to 1000";
    }
    if (name == "whenFull")
    {
        return assign(parseEnum(value, kWhenFull), event.whenFull)
                   ? ""
                   : "one of stop-oldest, stop-quietest, refuse";
    }
    if (name == "loops")
    {
        return assign(value.toBool(), event.loops) ? "" : "true or false";
    }
    if (name == "streams")
    {
        return assign(value.toBool(), event.streams) ? "" : "true or false";
    }
    if (name == "distance")
    {
        const std::optional<SoundRange> range = parseRange(value, kMinDistance, kMaxDistance);
        if (!range || range->minimum == range->maximum)
        {
            return "the nearest and the farthest distance, in meters";
        }
        // The attenuation may have come before.
        SoundDistance distance = event.distance.value_or(SoundDistance{});
        distance.nearest = range->minimum;
        distance.farthest = range->maximum;
        event.distance = distance;
        return "";
    }
    if (name == "attenuation")
    {
        SoundDistance distance = event.distance.value_or(SoundDistance{});
        const bool valid = assign(parseEnum(value, kAttenuations), distance.attenuation);
        event.distance = distance;
        return valid ? "" : "one of natural, linear";
    }
    return "one of the members that an event has";
}

} // namespace

std::string_view toString(Attenuation attenuation)
{
    switch (attenuation)
    {
        case Attenuation::Natural:
            return "Natural";
        case Attenuation::Linear:
            return "Linear";
    }
    return "Unknown";
}

std::string_view toString(WhenFull whenFull)
{
    switch (whenFull)
    {
        case WhenFull::StopOldest:
            return "Stop oldest";
        case WhenFull::StopQuietest:
            return "Stop quietest";
        case WhenFull::Refuse:
            return "Refuse";
    }
    return "Unknown";
}

f32 distanceGain(Attenuation attenuation, f32 nearest, f32 farthest, f32 distance)
{
    if (distance <= nearest)
    {
        return 1.0f;
    }
    // Not a NaN either.
    if (!(distance < farthest))
    {
        return 0.0f;
    }
    const f32 way = (distance - nearest) / (farthest - nearest);
    if (attenuation == Attenuation::Linear)
    {
        return 1.0f - way;
    }
    // Hardly different from nearest / distance until the last part of the way.
    const f32 square = way * way;
    return nearest / distance * (1.0f - square * square);
}

std::optional<std::vector<SoundEventDesc>> parseSoundBank(std::string_view text, std::string_view path)
{
    const std::optional<Json> file = Json::parse(text, path);
    if (!file)
    {
        return std::nullopt; // parse has logged why
    }
    const Json* const version = file->find("version");
    const Json* const list = file->find("events");
    if (version == nullptr || version->toInteger() != kVersion || list == nullptr || !list->isObject())
    {
        logError("Sounds: {} has no \"version\" {} or no \"events\"", path, kVersion);
        return std::nullopt;
    }
    // Up to its last '/', which it has: "content:/sounds/".
    const std::string_view folder = path.substr(0, path.rfind('/') + 1);

    std::vector<SoundEventDesc> events;
    bool valid = true;
    for (const JsonMember& member : list->members())
    {
        SoundEventDesc event;
        event.name = member.name;
        if (event.name.empty() ||
            std::ranges::find(events, event.name, &SoundEventDesc::name) != events.end())
        {
            logError("Sounds: in {}, two events have the name '{}', or it is empty", path, event.name);
            valid = false;
            continue;
        }
        for (const JsonMember& part : member.value.members())
        {
            if (const std::string_view expected = parseMember(part, folder, event); !expected.empty())
            {
                logError("Sounds: in {}, '{}' of '{}' is not {}", path, part.name, event.name, expected);
                valid = false;
            }
        }
        if (member.value.find("sounds") == nullptr)
        {
            logError("Sounds: in {}, '{}' has no \"sounds\"", path, event.name);
            valid = false;
        }
        if (member.value.find("attenuation") != nullptr && member.value.find("distance") == nullptr)
        {
            logError("Sounds: in {}, '{}' has an \"attenuation\" and no \"distance\"", path, event.name);
            valid = false;
        }
        events.push_back(std::move(event));
    }
    return valid ? std::optional(std::move(events)) : std::nullopt;
}

} // namespace kay::audio
