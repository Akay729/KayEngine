// SPDX-License-Identifier: MIT
#include "BlockCompressor.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include <bc7decomp.h>
#include <bc7enc.h>
#include <ert.h>
#include <rgbcx.h>

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Profile.h"

namespace kay::import
{
namespace
{

using assets::PixelFormat;

// The RGBA8 pixels of a block, row by row.
using BlockPixels = std::array<std::byte, 64>;
static_assert(sizeof(ert::color_rgba) * 16 == sizeof(BlockPixels));

// Rows of blocks compressed together: a job, and as far as the reduction looks for blocks alike. Fixed, so
// that the result does not change with the number of threads.
constexpr u32 kRowsPerBand = 16;

// Measured on the textures of the test room: more effort than this takes up to twice the time for 0.1 dB.
constexpr u32 kBc7Effort = 1;

// The encoders fill their tables once for the whole program.
void prepareEncoders()
{
    static const bool ready = []
    {
        bc7enc_compress_block_init();
        rgbcx::init(); // of BC4 and BC5
        return true;
    }();
    KAY_ASSERT(ready);
}

[[nodiscard]] bc7enc_compress_block_params bc7Params()
{
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    // The same weight for every channel: the encoder's other choice is for photographs only.
    bc7enc_compress_block_params_init_linear_weights(&params);
    params.m_uber_level = kBc7Effort;
    return params;
}

[[nodiscard]] bool unpackBc7(const void* block, ert::color_rgba* pixels, u32, void*)
{
    return bc7decomp::unpack_bc7(block, reinterpret_cast<bc7decomp::color_rgba*>(pixels));
}

[[nodiscard]] bool unpackBc4(const void* block, ert::color_rgba* pixels, u32, void*)
{
    rgbcx::unpack_bc4(block, pixels->m_c);
    return true;
}

// Makes blocks alike the same (TextureOptions::reduction). `pixels` are those of `blocks`.
void reduceEntropy(PixelFormat format, std::span<std::byte> blocks, std::span<const BlockPixels> pixels,
                   f32 reduction)
{
    ert::reduce_entropy_params params;
    params.m_lambda = reduction;
    params.m_lookback_window_size = 128;
    params.m_try_two_matches = true;
    const auto count = static_cast<u32>(pixels.size());
    const auto stride = static_cast<u32>(assets::pixelBytes(format, 4, 4));
    const f32 strength = std::min(1.0f, reduction / 4.0f);
    u32 changed = 0;
    if (format == PixelFormat::Bc7)
    {
        // The scales of the smooth blocks, here and below, are those of the encoder's own program.
        params.m_smooth_block_max_mse_scale = 15.0f + 35.0f * strength;
        ert::reduce_entropy(blocks.data(), count, stride, stride, 4, 4, 4,
                            reinterpret_cast<const ert::color_rgba*>(pixels.data()), params, changed,
                            unpackBc7, nullptr);
        return;
    }
    // BC5 is a block of BC4 for red and one for green: each is a list of its own.
    params.m_smooth_block_max_mse_scale = 10.0f + 20.0f * strength;
    params.m_color_weights[1] = 0;
    params.m_color_weights[2] = 0;
    params.m_color_weights[3] = 0;
    std::vector<ert::color_rgba> values(usize{count} * 16);
    for (u32 channel = 0; channel * 8 < stride; ++channel)
    {
        for (usize i = 0; i < values.size(); ++i)
        {
            values[i] = {{std::to_integer<u8>(pixels[i / 16][i % 16 * 4 + channel]), 0, 0, 0}};
        }
        ert::reduce_entropy(blocks.data() + channel * 8, count, stride, 8, 4, 4, 1, values.data(), params,
                            changed, unpackBc4, nullptr);
    }
}

} // namespace

void compressBlocks(PixelFormat format, u32 width, u32 height, std::span<const std::byte> pixels,
                    std::span<std::byte> blocks, f32 reduction, JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Compress blocks");
    KAY_ASSERT(format != PixelFormat::Rgba8);
    KAY_ASSERT(pixels.size() == assets::pixelBytes(PixelFormat::Rgba8, width, height));
    KAY_ASSERT(blocks.size() == assets::pixelBytes(format, width, height));
    prepareEncoders();
    const usize blockBytes = assets::pixelBytes(format, 4, 4);
    const u32 columns = (width + 3) / 4;
    const u32 rows = (height + 3) / 4;
    const bc7enc_compress_block_params params = bc7Params();

    const auto readBlock = [&](u32 column, u32 row)
    {
        BlockPixels block;
        for (u32 i = 0; i < 16; ++i)
        {
            const u32 x = std::min(column * 4 + i % 4, width - 1);
            const u32 y = std::min(row * 4 + i / 4, height - 1);
            std::memcpy(block.data() + usize{i} * 4, pixels.data() + (usize{y} * width + x) * 4, 4);
        }
        return block;
    };
    const auto compressBand = [&](u32 band)
    {
        const u32 firstRow = band * kRowsPerBand;
        const u32 endRow = std::min(rows, firstRow + kRowsPerBand);
        std::vector<BlockPixels> read;
        read.reserve(usize{endRow - firstRow} * columns);
        for (u32 row = firstRow; row < endRow; ++row)
        {
            for (u32 column = 0; column < columns; ++column)
            {
                const BlockPixels& block = read.emplace_back(readBlock(column, row));
                std::byte* const target = blocks.data() + (usize{row} * columns + column) * blockBytes;
                const u8* const source = reinterpret_cast<const u8*>(block.data());
                if (format == PixelFormat::Bc7)
                {
                    bc7enc_compress_block(target, source, &params);
                }
                else if (format == PixelFormat::Bc5)
                {
                    rgbcx::encode_bc5_hq(target, source);
                }
                else
                {
                    rgbcx::encode_bc4_hq(target, source);
                }
            }
        }
        if (reduction > 0.0f)
        {
            reduceEntropy(format,
                          blocks.subspan(usize{firstRow} * columns * blockBytes, read.size() * blockBytes),
                          read, reduction);
        }
    };
    const u32 bands = (rows + kRowsPerBand - 1) / kRowsPerBand;
    if (jobs != nullptr && bands > 1)
    {
        jobs->parallelFor(bands, 1,
                          [&](u32 begin, u32 end, u32)
                          {
                              for (u32 band = begin; band < end; ++band)
                              {
                                  compressBand(band);
                              }
                          });
        return;
    }
    for (u32 band = 0; band < bands; ++band)
    {
        compressBand(band);
    }
}

} // namespace kay::import
