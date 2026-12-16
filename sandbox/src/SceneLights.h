// SPDX-License-Identifier: MIT
#pragma once

// The lights of the sandbox's scene: where a light stands and shines, as the window "Scene" (SceneWindow.h)
// changes it, and the file that keeps them, beside the scene's own. Compiled into the tests too
// (tests/sandbox/).

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "kay/assets/LightsFile.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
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

// The transform of a node whose light shines from `placement`: along the node's -Z axis.
[[nodiscard]] math::Mat4 lightTransform(const LightPlacement& placement);
// The inverse, for a node's world transform: its scale and its roll around the light's axis, which change
// nothing in the light, are left out.
[[nodiscard]] LightPlacement lightPlacement(const math::Mat4& world);

// The lights of `asset` as its nodes place them, in the order of the nodes.
[[nodiscard]] std::vector<assets::PlacedLight> placedLights(const assets::SceneAsset& asset);
// The lights of `scene`, with the world transforms of the last Scene::updateTransforms.
[[nodiscard]] std::vector<assets::PlacedLight> placedLights(const scene::Scene& scene);

// Adds `light` to `scene` on a root node of its own, with its name: moving that node moves nothing else.
scene::LightHandle addLight(scene::Scene& scene, const assets::PlacedLight& light);

// Makes `light` the one that casts the shadow (assets::Light::castsShadow), and no other light of `scene`; an
// invalid handle leaves no light casting it.
void chooseShadowLight(scene::Scene& scene, scene::LightHandle light);
// The same for the spot light named `name` (--shadow). False when `scene` has no spot light of that name:
// nothing changes then.
[[nodiscard]] bool chooseShadowLight(scene::Scene& scene, std::string_view name);

// The file that keeps the lights of the scene in `scenePath`, beside it: room.lights.gltf for room.glb
// (assets::saveLights writes it, assets::loadGltf reads it).
[[nodiscard]] std::filesystem::path lightsPath(const std::filesystem::path& scenePath);

// Where the lights of the scene in `scenePath` are saved: in the file above. The scenes of `scenesFolder`
// (bin/content/scenes/) are copies that the build makes of those in `sourceFolder` (content/scenes/ of the
// repository): their lights are saved there first, or the next build would bring the previous ones back.
[[nodiscard]] std::vector<std::filesystem::path> lightsSavePaths(const std::filesystem::path& scenePath,
                                                                 const std::filesystem::path& scenesFolder,
                                                                 const std::filesystem::path& sourceFolder);

// Saves the lights of `scene` into each of `paths`, in their order. False (logged) as soon as one fails.
[[nodiscard]] bool saveSceneLights(const scene::Scene& scene, std::span<const std::filesystem::path> paths);

} // namespace kay::sandbox
