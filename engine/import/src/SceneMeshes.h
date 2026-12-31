// SPDX-License-Identifier: MIT
#pragma once

#include <vector>

#include "kay/assets/SceneAsset.h"

namespace kay::import
{

// Takes away the meshes of `candidates`, one flag for each mesh of `asset`, that no node uses: those that
// said something about the scene with their shape, and are not drawn.
void removeUnusedMeshes(assets::SceneAsset& asset, std::vector<bool> candidates);

} // namespace kay::import
