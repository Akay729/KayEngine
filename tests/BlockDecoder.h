// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "kay/core/Types.h"

namespace kay::tests
{

// The compressed formats of the textures, whichever module names them.
enum class BlockFormat : u8
{
    Bc4,
    Bc5,
    Bc7,
};

// The RGBA8 pixels of `blocks`, an image of `width` x `height` as the decoders of bc7enc_rdo read it: the
// reference for what the GPU samples and for what the cooker loses. The channels that a format does not have
// are 0, alpha is 255.
[[nodiscard]] std::vector<std::byte> decodeBlocks(BlockFormat format, u32 width, u32 height,
                                                  std::span<const std::byte> blocks);

} // namespace kay::tests
