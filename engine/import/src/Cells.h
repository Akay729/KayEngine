// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/assets/SceneAsset.h"

namespace kay::import
{

// Turns the nodes "cell.<name>" and "portal.<cell>.<cell>" of `asset` (loadGltf) into its cells and portals.
// The nodes stay, without their meshes; the meshes that only they used go away. False, after logging why with
// `path`, when one of them makes no sense.
[[nodiscard]] bool extractCells(assets::SceneAsset& asset, std::string_view path);

} // namespace kay::import
