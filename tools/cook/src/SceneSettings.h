// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "AssetMeta.h"
#include "kay/assets/SceneAsset.h"

namespace kay::cook
{

// Changes `scene`, as its file has it, into what its .meta asks for: which materials are transparent and what
// they are made of, which nodes the physics can move and which ones follow others. An attached node stays
// where it is, but becomes a child, and the order of the nodes can change. False, after logging why, when the
// .meta names something that the scene does not have.
[[nodiscard]] bool applySettings(assets::SceneAsset& scene, const AssetMeta& meta, std::string_view source);

} // namespace kay::cook
