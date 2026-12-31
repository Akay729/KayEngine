// SPDX-License-Identifier: MIT
#include "BlockDecoder.h"

#include <array>
#include <cstring>

#include <bc7decomp.h>
#include <doctest/doctest.h>
#include <rgbcx.h>

namespace kay::tests
{

std::vector<std::byte> decodeBlocks(BlockFormat format, u32 width, u32 height,
                                    std::span<const std::byte> blocks)
{
    const usize blockBytes = format == BlockFormat::Bc4 ? 8 : 16;
    const u32 columns = (width + 3) / 4;
    const u32 rows = (height + 3) / 4;
    REQUIRE(blocks.size() == usize{columns} * rows * blockBytes);
    std::vector<std::byte> image(usize{width} * height * 4);
    for (u32 row = 0; row < rows; ++row)
    {
        for (u32 column = 0; column < columns; ++column)
        {
            const std::byte* const block = blocks.data() + (usize{row} * columns + column) * blockBytes;
            std::array<bc7decomp::color_rgba, 16> pixels; // which does not set itself to zero
            pixels.fill(bc7decomp::color_rgba(0, 0, 0, 255));
            switch (format)
            {
                case BlockFormat::Bc4:
                    rgbcx::unpack_bc4(block, &pixels[0].r);
                    break;
                case BlockFormat::Bc5:
                    rgbcx::unpack_bc5(block, pixels.data());
                    break;
                case BlockFormat::Bc7:
                    REQUIRE(bc7decomp::unpack_bc7(block, pixels.data()));
                    break;
            }
            for (u32 y = 0; y < 4 && row * 4 + y < height; ++y)
            {
                for (u32 x = 0; x < 4 && column * 4 + x < width; ++x)
                {
                    const usize target = (usize{row * 4 + y} * width + column * 4 + x) * 4;
                    std::memcpy(image.data() + target, &pixels[usize{y} * 4 + x], 4);
                }
            }
        }
    }
    return image;
}

} // namespace kay::tests
