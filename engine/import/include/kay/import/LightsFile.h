// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <filesystem>
#include <span>
#include <string_view>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"

namespace kay::import
{

// How the name of a file of lights ends: room.lights.gltf beside room.glb. kay-cook does not take it for a
// scene.
inline constexpr std::string_view kLightsFileSuffix = ".lights.gltf";

// A light and where it stands.
struct PlacedLight
{
    assets::Light light;
    std::array<f32, 3> position = {0.0f, 0.0f, 0.0f}; // meters
    // Where directional and spot lights shine: any length but 0. Point lights have no direction.
    std::array<f32, 3> direction = {0.0f, 0.0f, -1.0f};
};

// Writes `lights` to `path` as a glTF 2.0 file (.gltf) that holds nothing else: one node for each light, with
// its name, its position and the rotation that turns -Z into its direction, and the lights themselves in the
// extension KHR_lights_punctual. loadGltf reads them back as they were, the directions within a few
// millionths of a radian. A scene can keep its lights in a file of this kind, beside its own, and change them
// without being exported again. The numbers are as short as they can be, and each light has a line of its
// own, so the file is easy to read and to compare with a previous one.
//
// The file changes all at once (replaceBinaryFile): a failure leaves the previous one as it was. False, after
// logging why, when a value is not finite, a direction is missing or the file cannot be written.
[[nodiscard]] bool saveLights(std::span<const PlacedLight> lights, const std::filesystem::path& path);

} // namespace kay::import
