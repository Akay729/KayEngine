// SPDX-License-Identifier: MIT
// import::saveLights: what it writes, and that import::loadGltf reads it back.
#include <array>
#include <cmath>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/LightsFile.h"

namespace
{

using kay::f32;
using kay::usize;
using kay::assets::Light;
using kay::assets::LightType;
using kay::assets::SceneAsset;
using kay::import::PlacedLight;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

using Vector3 = std::array<f32, 3>;

[[nodiscard]] PlacedLight placedLight(std::string name, LightType type, const Vector3& position,
                                      const Vector3& direction)
{
    PlacedLight placed;
    placed.light.name = std::move(name);
    placed.light.type = type;
    placed.position = position;
    placed.direction = direction;
    return placed;
}

// Where the light of a node shines: its -Z axis.
[[nodiscard]] Vector3 directionOf(const std::array<f32, 16>& transform)
{
    return {-transform[8], -transform[9], -transform[10]};
}

[[nodiscard]] Vector3 normalized(const Vector3& vector)
{
    const f32 length = std::hypot(vector[0], vector[1], vector[2]);
    return {vector[0] / length, vector[1] / length, vector[2] / length};
}

} // namespace

TEST_CASE("import::saveLights: the lights are read back as they were")
{
    std::vector<PlacedLight> lights;
    // Names that JSON must escape, and one that it must not touch.
    lights.push_back(placedLight("Lamp \"A\" C:\\lamps\n\x01", LightType::Point, {-0.878f, 1.6f, 4.834f},
                                 {0.0f, 0.0f, 0.0f}));
    lights.back().light.color = {1.0f, 0.78f, 0.55f};
    lights.back().light.intensity = 64.0f;
    lights.back().light.range = 12.5f;
    lights.push_back(
        placedLight("Caff\u00e8 \u2615", LightType::Spot, {1e-7f, -3.4f, 123456.78f}, {-0.5f, -0.8f, -0.6f}));
    lights.back().light.color = {0.1f, 0.2f, 1.0f / 3.0f};
    lights.back().light.intensity = 1.5e6f;
    lights.back().light.innerConeAngle = 0.3f;
    lights.back().light.outerConeAngle = 0.7f;
    lights.back().light.castsShadow = true;
    // Every axis, and directions close to +Z, the one half a turn away from where a light shines by default.
    for (const Vector3& direction :
         {Vector3{1.0f, 0.0f, 0.0f}, Vector3{-1.0f, 0.0f, 0.0f}, Vector3{0.0f, 1.0f, 0.0f},
          Vector3{0.0f, -1.0f, 0.0f}, Vector3{0.0f, 0.0f, 1.0f}, Vector3{0.0f, 0.0f, -1.0f},
          Vector3{0.0f, 0.0f, 25.0f}, Vector3{1e-4f, 0.0f, 1.0f}, Vector3{-2e-3f, 1e-3f, 1.0f}})
    {
        lights.push_back(placedLight("Sun", LightType::Directional, {0.0f, 0.0f, 0.0f}, direction));
    }

    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path file = scratch.path() / "room.lights.gltf";
    REQUIRE(kay::import::saveLights(lights, file));
    // JSON has no control characters inside its strings; cgltf, less strict, would read them back anyway.
    const std::optional<std::string> text = kay::readTextFile(file);
    REQUIRE(text.has_value());
    CHECK(text->find(R"("Lamp \"A\" C:\\lamps\u000a\u0001")") != std::string::npos);
    const std::optional<SceneAsset> loaded = kay::import::loadGltf(file);
    REQUIRE(loaded.has_value());
    CHECK(loaded->meshes.empty());
    REQUIRE(loaded->lights.size() == lights.size());
    REQUIRE(loaded->nodes.size() == lights.size());
    for (usize i = 0; i < lights.size(); ++i)
    {
        CAPTURE(i);
        const Light& expected = lights[i].light;
        const Light& actual = loaded->lights[i];
        CHECK(actual.name == expected.name);
        CHECK((actual.type == expected.type));
        // Exactly: each number has the digits that tell it from its neighbors.
        CHECK(actual.color == expected.color);
        CHECK(actual.intensity == expected.intensity);
        CHECK(actual.range == expected.range);
        CHECK(actual.castsShadow == expected.castsShadow);
        if (expected.type == LightType::Spot)
        {
            CHECK(actual.innerConeAngle == expected.innerConeAngle);
            CHECK(actual.outerConeAngle == expected.outerConeAngle);
        }
        const kay::assets::Node& node = loaded->nodes[i];
        CHECK(node.name == expected.name);
        CHECK(node.light == i);
        CHECK(node.parent == kay::assets::kNoIndex);
        CHECK(Vector3{node.worldTransform[12], node.worldTransform[13], node.worldTransform[14]} ==
              lights[i].position);
        if (expected.type != LightType::Point)
        {
            const Vector3 direction = directionOf(node.worldTransform);
            const Vector3 wanted = normalized(lights[i].direction);
            for (usize axis = 0; axis < 3; ++axis)
            {
                CAPTURE(axis);
                CHECK(std::abs(direction[axis] - wanted[axis]) <= 3e-6f);
            }
        }
    }
}

TEST_CASE("import::saveLights: one line for each light, short numbers, no lists when there are no lights")
{
    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path file = scratch.path() / "room.lights.gltf";

    std::vector<PlacedLight> lights;
    lights.push_back(placedLight("Lamp", LightType::Point, {-0.88f, 1.6f, 4.0f}, {0.0f, -1.0f, 0.0f}));
    lights.back().light.color = {1.0f, 0.78f, 0.55f};
    lights.back().light.intensity = 64.0f;
    lights.push_back(placedLight("Spot", LightType::Spot, {0.0f, 3.4f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    lights.back().light.intensity = 800.0f;
    lights.back().light.range = 20.0f;
    lights.back().light.innerConeAngle = 0.25f;
    lights.back().light.outerConeAngle = 0.4f;
    lights.back().light.castsShadow = true;
    REQUIRE(kay::import::saveLights(lights, file));
    const std::optional<std::string> text = kay::readTextFile(file);
    REQUIRE(text.has_value());
    CHECK(*text == R"({
  "asset": {"version": "2.0", "generator": "KayEngine"},
  "scene": 0,
  "scenes": [{"nodes": [0, 1]}],
  "nodes": [
    {"name": "Lamp", "translation": [-0.88, 1.6, 4], "extensions": {"KHR_lights_punctual": {"light": 0}}},
    {"name": "Spot", "translation": [0, 3.4, 0], "rotation": [0, 1, 0, 0], "extensions": {"KHR_lights_punctual": {"light": 1}}}
  ],
  "extensionsUsed": ["KHR_lights_punctual"],
  "extensions": {
    "KHR_lights_punctual": {
      "lights": [
        {"name": "Lamp", "type": "point", "color": [1, 0.78, 0.55], "intensity": 64},
        {"name": "Spot", "type": "spot", "color": [1, 1, 1], "intensity": 800, "range": 20, "spot": {"innerConeAngle": 0.25, "outerConeAngle": 0.4}, "extras": {"castsShadow": true}}
      ]
    }
  }
}
)");

    REQUIRE(kay::import::saveLights({}, file));
    const std::optional<SceneAsset> empty = kay::import::loadGltf(file);
    REQUIRE(empty.has_value());
    CHECK(empty->nodes.empty());
    CHECK(empty->lights.empty());
}

TEST_CASE("import::loadGltf: a light casts the shadow only when its extras say castsShadow true")
{
    // The flag as saveLights writes it, with other spaces, false, under another key, and without extras.
    constexpr std::string_view kText = R"({
    "asset": {"version": "2.0"},
    "extensionsUsed": ["KHR_lights_punctual"],
    "extensions": {"KHR_lights_punctual": {"lights": [
        {"name": "A", "type": "spot", "extras": {"castsShadow": true}},
        {"name": "B", "type": "spot", "extras": {"note": "x", "castsShadow"
            :
            true}},
        {"name": "C", "type": "spot", "extras": {"castsShadow": false}},
        {"name": "D", "type": "spot", "extras": {"shadow": true, "note": "castsShadow"}},
        {"name": "E", "type": "point"}]}},
    "nodes": [
        {"extensions": {"KHR_lights_punctual": {"light": 0}}},
        {"extensions": {"KHR_lights_punctual": {"light": 1}}},
        {"extensions": {"KHR_lights_punctual": {"light": 2}}},
        {"extensions": {"KHR_lights_punctual": {"light": 3}}},
        {"extensions": {"KHR_lights_punctual": {"light": 4}}}],
    "scenes": [{"nodes": [0, 1, 2, 3, 4]}],
    "scene": 0
})";
    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path file = scratch.path() / "flags.gltf";
    REQUIRE(kay::writeBinaryFile(file, std::as_bytes(std::span(kText))));
    const std::optional<SceneAsset> loaded = kay::import::loadGltf(file);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->lights.size() == 5);
    std::vector<bool> casts;
    for (const Light& light : loaded->lights)
    {
        casts.push_back(light.castsShadow);
    }
    CHECK(casts == std::vector<bool>{true, true, false, false, false});
}

TEST_CASE("import::saveLights: a light that cannot be written leaves the previous file as it was")
{
    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path file = scratch.path() / "room.lights.gltf";
    const PlacedLight good = placedLight("Good", LightType::Spot, {1.0f, 2.0f, 3.0f}, {0.0f, -1.0f, 0.0f});
    REQUIRE(kay::import::saveLights(std::array{good}, file));
    const std::optional<std::string> before = kay::readTextFile(file);
    REQUIRE(before.has_value());

    constexpr f32 kNan = std::numeric_limits<f32>::quiet_NaN();
    constexpr f32 kInfinity = std::numeric_limits<f32>::infinity();
    std::vector<PlacedLight> bad(9, good);
    bad[0].light.intensity = kNan;
    bad[1].light.range = kInfinity;
    bad[2].light.color[2] = kNan;
    bad[3].light.innerConeAngle = kNan;
    bad[4].light.outerConeAngle = -kInfinity;
    bad[5].position[1] = kInfinity;
    bad[6].direction = {0.0f, 0.0f, 0.0f};
    bad[7].direction = {kNan, 0.0f, 1.0f};
    bad[8].direction = {0.0f, kInfinity, 0.0f};
    const ExpectedErrors expectedErrors;
    for (usize i = 0; i < bad.size(); ++i)
    {
        CAPTURE(i);
        CHECK_FALSE(kay::import::saveLights(std::array{good, bad[i]}, file));
    }
    CHECK_FALSE(kay::import::saveLights(std::array{good}, scratch.path() / "missing" / "room.lights.gltf"));
    CHECK(kay::readTextFile(file) == before);
}
