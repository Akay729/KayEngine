// SPDX-License-Identifier: MIT
#include "SceneMeshes.h"

#include <utility>

#include "kay/core/Types.h"

namespace kay::import
{

void removeUnusedMeshes(assets::SceneAsset& asset, std::vector<bool> candidates)
{
    for (const assets::Node& node : asset.nodes)
    {
        if (node.mesh != assets::kNoIndex)
        {
            candidates[node.mesh] = false;
        }
    }
    std::vector<u32> places(asset.meshes.size());
    u32 kept = 0;
    for (usize i = 0; i < asset.meshes.size(); ++i)
    {
        places[i] = kept;
        if (!candidates[i])
        {
            if (kept != i)
            {
                asset.meshes[kept] = std::move(asset.meshes[i]);
            }
            ++kept;
        }
    }
    asset.meshes.resize(kept);
    for (assets::Node& node : asset.nodes)
    {
        node.mesh = node.mesh != assets::kNoIndex ? places[node.mesh] : assets::kNoIndex;
    }
}

} // namespace kay::import
