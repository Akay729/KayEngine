// SPDX-License-Identifier: MIT
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/audio/SoundBank.h"

using namespace kay;
using namespace kay::audio;

namespace
{

// A file with one event, whose members are `members`.
[[nodiscard]] std::optional<std::vector<SoundEventDesc>> parseEvent(std::string_view members)
{
    const std::string text =
        std::string(R"({"version": 1, "events": {"Hit": {)") + std::string(members) + "}}}";
    return parseSoundBank(text, "content:/sounds/test.sounds.json");
}

} // namespace

TEST_CASE("audio::parseSoundBank: an event has what the file says")
{
    const auto events = parseEvent(R"("sounds": ["a.wav", "wood/b.wav"], "volume": [0.5, 0.75], "pitch": 1.5,
        "bus": "interface", "priority": 90, "maxInstances": 3, "whenFull": "stop-quietest",
        "attenuation": "linear", "distance": [2, 30], "loops": true, "streams": true)");
    REQUIRE(events.has_value());
    REQUIRE(events->size() == 1);
    const SoundEventDesc& event = events->front();
    CHECK(event.name == "Hit");
    REQUIRE(event.sounds.size() == 2);
    CHECK(event.sounds[0] == "content:/sounds/a.wav");
    CHECK(event.sounds[1] == "content:/sounds/wood/b.wav");
    CHECK((event.volume == SoundRange{0.5f, 0.75f}));
    CHECK((event.pitch == SoundRange{1.5f, 1.5f}));
    CHECK((event.bus == Bus::Interface));
    CHECK(event.priority == 90);
    CHECK(event.maxInstances == 3);
    CHECK((event.whenFull == WhenFull::StopQuietest));
    REQUIRE(event.distance.has_value());
    CHECK(event.distance->nearest == 2.0f);
    CHECK(event.distance->farthest == 30.0f);
    CHECK((event.distance->attenuation == Attenuation::Linear));
    CHECK(event.loops);
    CHECK(event.streams);
}

TEST_CASE("audio::parseSoundBank: only the sounds must be there")
{
    const auto events = parseEvent(R"("sounds": ["a.wav"])");
    REQUIRE(events.has_value());
    const SoundEventDesc& event = events->front();
    CHECK((event.volume == SoundRange{1.0f, 1.0f}));
    CHECK((event.bus == Bus::Effects));
    CHECK(event.maxInstances == 0);
    CHECK_FALSE(event.distance.has_value());
    CHECK_FALSE(event.loops);
    CHECK_FALSE(event.streams);
    // The distances alone fall off as in the open air.
    const auto placed = parseEvent(R"("sounds": ["a.wav"], "distance": [1, 5])");
    REQUIRE(placed.has_value());
    CHECK((placed->front().distance->attenuation == Attenuation::Natural));
}

TEST_CASE("audio::parseSoundBank: a mistake is an error")
{
    const tests::ExpectedErrors expected;
    for (const std::string_view members : {
             R"("volume": 1)", // no sounds
             R"("sounds": [])",
             R"("sounds": "a.wav")",
             R"("sounds": ["a.wav", 3])",
             R"("sounds": ["a.wav"], "volume": -1)",
             R"("sounds": ["a.wav"], "volume": [1, 0.5])",
             R"("sounds": ["a.wav"], "volume": [0.1, 0.5, 1])",
             R"("sounds": ["a.wav"], "volume": "loud")",
             R"("sounds": ["a.wav"], "pitch": 0)",
             R"("sounds": ["a.wav"], "bus": "Effects")",
             R"("sounds": ["a.wav"], "priority": 101)",
             R"("sounds": ["a.wav"], "priority": 0.5)",
             R"("sounds": ["a.wav"], "maxInstances": -1)",
             R"("sounds": ["a.wav"], "whenFull": "stop")",
             R"("sounds": ["a.wav"], "distance": 10)",
             R"("sounds": ["a.wav"], "distance": [0, 10])",
             R"("sounds": ["a.wav"], "attenuation": "linear")", // no distance
             R"("sounds": ["a.wav"], "distance": [1, 10], "attenuation": "square")",
             R"("sounds": ["a.wav"], "loops": 1)",
             R"("sounds": ["a.wav"], "streams": "yes")",
             R"("sounds": ["a.wav"], "loop": true)", // a name that is not there
         })
    {
        CAPTURE(members);
        CHECK_FALSE(parseEvent(members).has_value());
    }
    const auto parse = [](std::string_view text)
    {
        return parseSoundBank(text, "test.sounds.json");
    };
    CHECK_FALSE(parse("{").has_value());
    CHECK_FALSE(parse(R"({"events": {}})").has_value());
    CHECK_FALSE(parse(R"({"version": 2, "events": {}})").has_value());
    CHECK_FALSE(parse(R"({"version": 1, "events": []})").has_value());
    CHECK_FALSE(
        parse(R"({"version": 1, "events": {"A": {"sounds": ["a"]}, "A": {"sounds": ["b"]}}})").has_value());
    CHECK_FALSE(parse(R"({"version": 1, "events": {"": {"sounds": ["a"]}}})").has_value());
    CHECK(parse(R"({"version": 1, "events": {}})").has_value());
}

TEST_CASE("audio::distanceGain: from as loud as it gets to nothing")
{
    for (const Attenuation attenuation : kAttenuations)
    {
        CHECK(distanceGain(attenuation, 2.0f, 40.0f, 0.0f) == 1.0f);
        CHECK(distanceGain(attenuation, 2.0f, 40.0f, 2.0f) == 1.0f);
        CHECK(distanceGain(attenuation, 2.0f, 40.0f, 40.0f) == 0.0f);
        CHECK(distanceGain(attenuation, 2.0f, 40.0f, 1000.0f) == 0.0f);
        f32 before = 1.0f;
        for (f32 distance = 2.5f; distance <= 40.0f; distance += 0.5f)
        {
            const f32 gain = distanceGain(attenuation, 2.0f, 40.0f, distance);
            CHECK(gain < before);
            CHECK(before - gain < 0.25f); // no jump
            before = gain;
        }
    }
    // Half as loud at twice the distance.
    CHECK(distanceGain(Attenuation::Natural, 2.0f, 40.0f, 4.0f) == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(distanceGain(Attenuation::Natural, 2.0f, 40.0f, 8.0f) == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(distanceGain(Attenuation::Linear, 2.0f, 40.0f, 21.0f) == doctest::Approx(0.5f));
}
