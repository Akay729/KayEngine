// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/core/Hash.h"

namespace kay::import
{

// The KTX2 file (kay/assets/Ktx2.h) of `image`, with each level compressed by zstd: what assets::readKtx2
// reads. `key` says what it was made from (assets::ktx2Key). nullopt, after logging why, only when there is
// no memory to compress a level.
[[nodiscard]] std::optional<std::vector<std::byte>> writeKtx2(const assets::Image& image, const Hash128& key);

} // namespace kay::import
