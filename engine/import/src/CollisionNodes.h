// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/assets/SceneAsset.h"

namespace kay::import
{

// How the names of the nodes that give a shape for the collisions end.
inline constexpr std::string_view kCollisionSuffix = ".collision";

// Turns the nodes "<name>.collision" of `asset` (loadGltf) into the collision triangles of the mesh of the
// node `<name>`, or, when there is none, of the mesh `<name>`. The nodes stay, without their meshes; the
// meshes that only they used go away. False, after logging why with `path`, when one of them makes no sense.
[[nodiscard]] bool extractCollision(assets::SceneAsset& asset, std::string_view path);

} // namespace kay::import
