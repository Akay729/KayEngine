// SPDX-License-Identifier: MIT
// Private to import: the encoders of the BC formats.
#pragma once

#include <cstddef>
#include <span>

#include "kay/assets/Image.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::import
{

// Compresses `pixels`, `width` x `height` in RGBA8, into `blocks`, which has the pixelBytes of `format`, one
// of the BC formats: BC4 takes red, BC5 red and green. Where the image ends in the middle of a block, its
// last row and column fill it. `reduction` as in TextureOptions. The result does not depend on `jobs`.
void compressBlocks(assets::PixelFormat format, u32 width, u32 height, std::span<const std::byte> pixels,
                    std::span<std::byte> blocks, f32 reduction, JobSystem* jobs);

} // namespace kay::import
