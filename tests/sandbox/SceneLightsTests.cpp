// SPDX-License-Identifier: MIT
// The lights of the sandbox's scene (sandbox/src/SceneLights.h, compiled into the tests): where a light
// stands and shines, and the file that keeps the lights beside the scene.
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "SceneLights.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/game/SceneView.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::usize;
using kay::assets::LightType;
using kay::import::PlacedLight;
using kay::math::Mat4;
using kay::math::radians;
using kay::math::Vec3;
using kay::sandbox::LightPlacement;
using kay::sandbox::SceneSetup;
using kay::scene::Entity;
using kay::scene::Scene;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

void checkNear(const Vec3& actual, const Vec3& expected, f32 tolerance = 1e-5f)
{
    CAPTURE(actual.x);
    CAPTURE(actual.y);
    CAPTURE(actual.z);
    CHECK(glm::distance(actual, expected) <= tolerance);
}

[[nodiscard]] Vec3 toVec3(const std::array<f32, 3>& values)
{
    return {values[0], values[1], values[2]};
}

void writeText(const std::filesystem::path& path, std::string_view text)
{
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(text))));
}

// A glTF scene without meshes whose only light, "Own light", hangs from a node turned and moved by its
// parent.
constexpr std::string_view kSceneWithLight = R"({
    "asset": {"version": "2.0"},
    "extensionsUsed": ["KHR_lights_punctual"],
    "extensions": {"KHR_lights_punctual": {"lights": [
        {"name": "Own light", "type": "spot", "intensity": 30, "spot": {"outerConeAngle": 0.5}}]}},
    "nodes": [
        {"name": "Arm", "translation": [1, 2, 3], "rotation": [0, 0.70710678, 0, 0.70710678], "children": [1]},
        {"name": "Bulb", "translation": [0, 0, -2], "extensions": {"KHR_lights_punctual": {"light": 0}}}],
    "scenes": [{"nodes": [0]}],
    "scene": 0
})";

} // namespace

TEST_CASE("sandbox::lightTransform and lightPlacement: position and direction, the vertical included")
{
    for (const f32 yaw : {0.0f, 0.5f, -2.0f, 3.1f})
    {
        for (const f32 pitch : {0.0f, 0.7f, -1.2f, radians(89.9f), radians(-90.0f), radians(90.0f)})
        {
            CAPTURE(yaw);
            CAPTURE(pitch);
            const LightPlacement placement{Vec3(1.0f, -2.0f, 3.0f), yaw, pitch};
            const Mat4 transform = kay::sandbox::lightTransform(placement);
            checkNear(Vec3(transform[3]), placement.position);
            // Like a camera with the same angles, whose pitch stops before the vertical.
            kay::scene::Camera camera;
            camera.yaw = yaw;
            camera.pitch = pitch;
            checkNear(-Vec3(transform[2]), camera.forward());

            const LightPlacement back = kay::sandbox::lightPlacement(transform);
            checkNear(back.position, placement.position);
            CHECK(std::abs(back.yaw - yaw) <= 2e-4f);
            CHECK(std::abs(back.pitch - pitch) <= 1e-5f);

            // A scale changes nothing.
            const LightPlacement scaled =
                kay::sandbox::lightPlacement(glm::scale(transform, Vec3(2.0f, 2.0f, 5.0f)));
            CHECK(std::abs(scaled.yaw - yaw) <= 2e-4f);
            CHECK(std::abs(scaled.pitch - pitch) <= 1e-5f);
        }
    }
    // Nor does a turn around the light's own axis, away from the vertical.
    const Mat4 rolled =
        glm::rotate(kay::sandbox::lightTransform({Vec3(0.0f), 0.8f, -0.6f}), 1.3f, Vec3(0.0f, 0.0f, 1.0f));
    CHECK(kay::sandbox::lightPlacement(rolled).yaw == doctest::Approx(0.8f));
    CHECK(kay::sandbox::lightPlacement(rolled).pitch == doctest::Approx(-0.6f));
}

TEST_CASE("sandbox::addLight and placedLights: a light on an entity of its own, and back")
{
    Scene scene;
    PlacedLight spot;
    spot.light.name = "Spot";
    spot.light.type = LightType::Spot;
    spot.light.intensity = 900.0f;
    spot.position = {1.0f, 3.4f, -2.0f};
    spot.direction = {0.0f, -2.0f, 0.0f}; // of any length
    PlacedLight sun;
    sun.light.type = LightType::Directional;
    sun.direction = {0.6f, 0.0f, 0.8f};
    PlacedLight bulb;
    bulb.direction = {0.0f, 0.0f, 0.0f}; // a point light needs none
    for (const PlacedLight& light : {spot, sun, bulb})
    {
        const Entity entity = kay::sandbox::addLight(scene, light);
        CHECK_FALSE(scene.world().parent(entity).isValid());
        CHECK(scene.world().get<kay::scene::Name>(entity)->text == light.light.name);
    }
    CHECK(scene.world().store<kay::scene::Transform>().size() == 3);

    const std::vector<PlacedLight> lights = kay::sandbox::placedLights(scene);
    REQUIRE(lights.size() == 3);
    CHECK(lights[0].light.name == "Spot");
    CHECK((lights[0].light.type == LightType::Spot));
    CHECK(lights[0].light.intensity == 900.0f);
    CHECK(lights[0].position == spot.position);
    checkNear(toVec3(lights[0].direction), Vec3(0.0f, -1.0f, 0.0f));
    checkNear(toVec3(lights[1].direction), Vec3(0.6f, 0.0f, 0.8f));
    CHECK((lights[2].light.type == LightType::Point));
}

TEST_CASE("sandbox::chooseShadowLight: one spot light at most casts the shadow, by entity or by name")
{
    Scene scene;
    std::vector<Entity> entities;
    for (const auto& [name, type] :
         {std::pair{"A", LightType::Spot}, std::pair{"B", LightType::Spot}, std::pair{"C", LightType::Point}})
    {
        PlacedLight placed;
        placed.light.name = name;
        placed.light.type = type;
        placed.light.castsShadow = type == LightType::Point; // from a file written by hand
        placed.direction = {0.0f, -1.0f, 0.0f};
        entities.push_back(kay::sandbox::addLight(scene, placed));
    }
    const auto casting = [&]
    {
        std::vector<bool> casts;
        for (const Entity entity : entities)
        {
            casts.push_back(scene.world().get<kay::scene::LightSource>(entity)->light.castsShadow);
        }
        return casts;
    };

    CHECK(kay::sandbox::chooseShadowLight(scene, "B"));
    CHECK(casting() == std::vector<bool>{false, true, false});
    // A point light casts no shadow, and a name that is not there: nothing changes.
    CHECK_FALSE(kay::sandbox::chooseShadowLight(scene, "C"));
    CHECK_FALSE(kay::sandbox::chooseShadowLight(scene, "Missing"));
    CHECK_FALSE(kay::sandbox::chooseShadowLight(scene, ""));
    CHECK(casting() == std::vector<bool>{false, true, false});
    kay::sandbox::chooseShadowLight(scene, entities[0]);
    CHECK(casting() == std::vector<bool>{true, false, false});
    kay::sandbox::chooseShadowLight(scene, Entity{});
    CHECK(casting() == std::vector<bool>{false, false, false});
}

TEST_CASE(
    "sandbox::lightsPath and lightsSavePaths: beside the scene, and first where the build copies it from")
{
    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path scenes = scratch.path() / "bin" / "scenes";
    const std::filesystem::path source = scratch.path() / "content" / "scenes";
    const std::filesystem::path elsewhere = scratch.path() / "elsewhere";
    std::error_code error;
    for (const std::filesystem::path& folder : {scenes, source, elsewhere})
    {
        REQUIRE(std::filesystem::create_directories(folder, error));
    }
    writeText(scenes / "room.glb", "a copy");
    writeText(source / "room.glb", "its source");
    writeText(scenes / "mine.glb", "not from the repository");
    writeText(elsewhere / "room.glb", "another room");

    CHECK(kay::sandbox::lightsPath("folder/room.glb") ==
          std::filesystem::path("folder") / "room.lights.gltf");
    CHECK(kay::sandbox::lightsPath("room.v2.gltf") == std::filesystem::path("room.v2.lights.gltf"));

    using Paths = std::vector<std::filesystem::path>;
    CHECK((kay::sandbox::lightsSavePaths(scenes / "room.glb", scenes, source) ==
           Paths{source / "room.lights.gltf", scenes / "room.lights.gltf"}));
    CHECK((kay::sandbox::lightsSavePaths(scenes / "mine.glb", scenes, source) ==
           Paths{scenes / "mine.lights.gltf"}));
    CHECK((kay::sandbox::lightsSavePaths(elsewhere / "room.glb", scenes, source) ==
           Paths{elsewhere / "room.lights.gltf"}));
    // A sandbox copied to a machine without the repository.
    CHECK((kay::sandbox::lightsSavePaths(scenes / "room.glb", scenes, scratch.path() / "missing") ==
           Paths{scenes / "room.lights.gltf"}));
}

TEST_CASE("sandbox::setUpScene: the lights saved beside a scene replace its own and are read back equal")
{
    const ScratchDirectory scratch("kay-lights");
    const std::filesystem::path content = scratch.path() / "bin" / "content";
    const std::filesystem::path source = scratch.path() / "content";
    std::error_code error;
    for (const std::filesystem::path& folder : {content / "scenes", source / "scenes"})
    {
        REQUIRE(std::filesystem::create_directories(folder, error));
        writeText(folder / "room.gltf", kSceneWithLight);
    }

    // Without a lights file: the light of the scene, taken out of the asset, where its nodes place it.
    std::optional<SceneSetup> setup = kay::sandbox::setUpScene("room.gltf", {content, source});
    REQUIRE(setup.has_value());
    CHECK(setup->fromFile);
    CHECK(setup->name == "room.gltf");
    CHECK(setup->asset.lights.empty());
    REQUIRE(setup->asset.nodes.size() == 2);
    CHECK(setup->asset.nodes[1].light == kay::assets::kNoIndex);
    REQUIRE(setup->lights.size() == 1);
    CHECK(setup->lights[0].light.name == "Own light");
    CHECK(setup->lights[0].light.intensity == 30.0f);
    checkNear(toVec3(setup->lights[0].position), Vec3(-1.0f, 2.0f, 3.0f));
    checkNear(toVec3(setup->lights[0].direction), Vec3(-1.0f, 0.0f, 0.0f));
    REQUIRE(setup->lightsSavePaths.size() == 2);

    // Two lights, saved from the scene they stand in.
    Scene scene;
    kay::sandbox::addLight(scene, setup->lights[0]);
    PlacedLight lamp;
    lamp.light.name = "Lamp \"B\"";
    lamp.light.color = {1.0f, 0.78f, 0.55f};
    lamp.light.intensity = 64.0f;
    lamp.position = {-0.88f, 1.59f, 4.83f};
    kay::sandbox::addLight(scene, lamp);
    REQUIRE(kay::sandbox::saveSceneLights(scene, setup->lightsSavePaths));
    const std::optional<std::string> saved = kay::readTextFile(source / "scenes" / "room.lights.gltf");
    REQUIRE(saved.has_value());
    CHECK(kay::readTextFile(content / "scenes" / "room.lights.gltf") == saved);

    setup = kay::sandbox::setUpScene("room.gltf", {content, source});
    REQUIRE(setup.has_value());
    REQUIRE(setup->lights.size() == 2);
    for (usize i = 0; i < setup->lights.size(); ++i)
    {
        CAPTURE(i);
        const PlacedLight expected = kay::sandbox::placedLights(scene)[i];
        const PlacedLight& actual = setup->lights[i];
        CHECK(actual.light.name == expected.light.name);
        CHECK((actual.light.type == expected.light.type));
        CHECK(actual.light.color == expected.light.color);
        CHECK(actual.light.intensity == expected.light.intensity);
        CHECK(actual.light.outerConeAngle == expected.light.outerConeAngle);
        CHECK(actual.position == expected.position);
        checkNear(toVec3(actual.direction), toVec3(expected.direction));
    }

    // Saved again as they are, they give the same file.
    Scene again;
    for (const PlacedLight& light : setup->lights)
    {
        kay::sandbox::addLight(again, light);
    }
    REQUIRE(kay::sandbox::saveSceneLights(again, setup->lightsSavePaths));
    CHECK(kay::readTextFile(source / "scenes" / "room.lights.gltf") == saved);

    // No lights are saved too: the scene's own light does not come back.
    const Scene dark;
    REQUIRE(kay::sandbox::saveSceneLights(dark, setup->lightsSavePaths));
    setup = kay::sandbox::setUpScene("room.gltf", {content, source});
    REQUIRE(setup.has_value());
    CHECK(setup->lights.empty());

    // A lights file that cannot be read stops the sandbox: going on, "Save lights" would write over it.
    writeText(content / "scenes" / "room.lights.gltf", "{ this is not JSON");
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::sandbox::setUpScene("room.gltf", {content, source}).has_value());
}

TEST_CASE("sandbox::addFallbackLight: a scene without lights gets a directional light from above")
{
    Scene scene;
    CHECK(kay::sandbox::addFallbackLight(scene));
    CHECK(scene.world().store<kay::scene::LightSource>().size() == 1);
    scene.updateTransforms();
    kay::render::RenderView view;
    kay::game::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.lights.size() == 1);
    const kay::render::RenderLight& light = view.lights[0];
    CHECK(light.type == LightType::Directional);
    CHECK(light.intensity == kay::sandbox::kFallbackLightIlluminance);
    checkNear(light.color, {1.0f, 1.0f, 1.0f});
    // It shines along fallbackLightDirection: down, toward the faces the sandbox's cube shows first.
    const Vec3 direction = kay::sandbox::fallbackLightDirection();
    CHECK(glm::length(direction) == doctest::Approx(1.0f));
    checkNear(light.direction, direction);
    CHECK(direction.y < -0.5f);
    for (const Vec3& face : {Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f)})
    {
        CHECK(glm::dot(face, -direction) > 0.0f);
    }

    // A scene that has lights, its own or the fallback one, gets no other.
    CHECK_FALSE(kay::sandbox::addFallbackLight(scene));
    CHECK(scene.world().store<kay::scene::LightSource>().size() == 1);
}

TEST_CASE("sandbox::addLightCircle: point lights on a circle around a point, with the intensity shared")
{
    Scene scene;
    const Vec3 center(1.0f, 1.6f, -2.0f);
    kay::sandbox::addLightCircle(scene, center, 8);
    CHECK(scene.world().store<kay::scene::LightSource>().size() == 8);
    scene.updateTransforms();
    kay::render::RenderView view;
    kay::game::fillRenderView(scene, 1.0f, view);
    REQUIRE(view.lights.size() == 8);
    f32 total = 0.0f;
    for (const kay::render::RenderLight& light : view.lights)
    {
        CHECK(light.type == LightType::Point);
        CHECK(light.range == 0.0f);
        CHECK(light.position.y == doctest::Approx(center.y));
        CHECK(glm::length(light.position - center) == doctest::Approx(kay::sandbox::kLightCircleRadius));
        total += light.intensity;
    }
    CHECK(total == doctest::Approx(kay::sandbox::kLightCircleIntensity));
    // A scene with these lights gets no fallback light.
    CHECK_FALSE(kay::sandbox::addFallbackLight(scene));
}
