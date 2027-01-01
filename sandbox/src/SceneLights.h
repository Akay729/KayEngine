// SPDX-License-Identifier: MIT
#pragma once

// The lights of the sandbox's scene: where a light stands and shines, as the window "Scene" (SceneWindow.h)
// changes it, and the file that keeps them, beside the scene's own. Compiled into the tests too
// (tests/sandbox/).

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

// Where a light stands and shines, in world space. The angles are those of scene::Camera, so a light can take
// the place of the camera and shine where it looks; the pitch reaches the vertical.
struct LightPlacement
{
    math::Vec3 position{0.0f}; // meters
    f32 yaw = 0.0f;            // radians around +Y: 0 shines towards -Z, positive turns left
    f32 pitch = 0.0f;          // radians: positive shines up, -pi / 2 straight down
};

// The transform of an entity whose light shines from `placement`: along the entity's -Z axis.
[[nodiscard]] math::Mat4 lightTransform(const LightPlacement& placement);
// The inverse, for an entity's world transform: its scale and its roll around the light's axis, which change
// nothing in the light, are left out.
[[nodiscard]] LightPlacement lightPlacement(const math::Mat4& world);

// The lights of `asset` as its nodes place them, in the order of the nodes.
[[nodiscard]] std::vector<import::PlacedLight> placedLights(const assets::SceneAsset& asset);
// The lights of `scene`, with the world transforms of the last Scene::updateTransforms.
[[nodiscard]] std::vector<import::PlacedLight> placedLights(const scene::Scene& scene);

// Adds `light` to `scene` as an entity of its own, with its name and without a parent.
scene::Entity addLight(scene::Scene& scene, const import::PlacedLight& light);

// Makes `light` the one that casts the shadow (assets::Light::castsShadow), and no other light of `scene`;
// the invalid entity leaves no light casting it.
void chooseShadowLight(scene::Scene& scene, scene::Entity light);
// The same for the spot light named `name` (--shadow). False when `scene` has no spot light of that name:
// nothing changes then.
[[nodiscard]] bool chooseShadowLight(scene::Scene& scene, std::string_view name);

// The file that keeps the lights of the scene in `scenePath`, beside it: room.lights.gltf for room.glb
// (import::saveLights writes it, import::loadGltf reads it).
[[nodiscard]] std::filesystem::path lightsPath(const std::filesystem::path& scenePath);

// Where the lights of the scene in `scenePath` are saved: in the file above. The scenes of `scenesFolder`
// (bin/content/scenes/) are copies that the build makes of those in `sourceFolder` (content/scenes/ of the
// repository): their lights are saved there first, or the next build would bring the previous ones back.
[[nodiscard]] std::vector<std::filesystem::path> lightsSavePaths(const std::filesystem::path& scenePath,
                                                                 const std::filesystem::path& scenesFolder,
                                                                 const std::filesystem::path& sourceFolder);

// Saves the lights of `scene` into each of `paths`, in their order. False (logged) as soon as one fails.
[[nodiscard]] bool saveSceneLights(const scene::Scene& scene, std::span<const std::filesystem::path> paths);

// The level that a scene was made from, to take its lights back there.
class LevelLights
{
public:
    // `entities` are those of level.nodes, in their order: what Scene::addAsset has returned for the level
    // (scene::buildLevel).
    LevelLights(scene::Level level, std::vector<scene::Entity> entities);

    // Brings into the level the lights of `scene`, as its entities have them now: those that have changed or
    // moved, the new ones, each on a node of its own, and without those that are gone. Nothing else of the
    // level changes, not even what the physics has moved. Call Scene::updateTransforms first.
    void update(const scene::Scene& scene);
    [[nodiscard]] const scene::Level& level() const { return m_level; }

    // update, then writes the level into each of `paths`, in their order. False (logged) as soon as one
    // fails.
    [[nodiscard]] bool save(const scene::Scene& scene, std::span<const std::filesystem::path> paths);

private:
    scene::Level m_level;
    std::vector<scene::Entity> m_entities; // one for each of m_level.nodes
};

// The light the sandbox gives a scene that has none, so that it is not lit by the ambient light alone: a
// white directional light from above, with the illuminance of a room with its lamps on, in lux.
inline constexpr f32 kFallbackLightIlluminance = 200.0f;
// The unit vector it shines along: down, slanted toward -X and -Z, so that it lights the faces of the cube
// the sandbox starts looking at (+X, +Y, +Z) by different amounts.
[[nodiscard]] math::Vec3 fallbackLightDirection();

// Adds the fallback light to `scene` when it has no lights: a directional light on a new entity, named
// "Fallback light", turned so that its -Z axis points along fallbackLightDirection. Returns whether it added
// it; the scene's own lights replace it.
bool addFallbackLight(scene::Scene& scene);

// The lights of the sandbox's --lights, to measure the pass "Lighting" with a given number of lights: white
// point lights without a range, on a horizontal circle of kLightCircleRadius meters, kLightCircleIntensity
// candela in all, whatever their number: about 24 bulbs of 800 lumen.
inline constexpr f32 kLightCircleRadius = 0.5f;
inline constexpr f32 kLightCircleIntensity = 1500.0f;

// Adds `count` lights of the circle around `center`, each on an entity of its own: with the center where
// the camera starts, they light everything the camera sees there, the most work for the pass "Lighting".
void addLightCircle(scene::Scene& scene, const math::Vec3& center, u32 count);

} // namespace kay::sandbox
