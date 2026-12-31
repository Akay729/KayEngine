// SPDX-License-Identifier: MIT
#include "kay/io/Compression.h"

#include <zstd.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"

namespace kay::io
{

std::optional<std::vector<std::byte>> compress(std::span<const std::byte> bytes, i32 level)
{
    KAY_PROFILE_ZONE("Compress");
    KAY_ASSERT_MSG(level >= 1 && level <= kMaxCompressionLevel, "compress: a level from 1 to 19");
    std::vector<std::byte> compressed(ZSTD_compressBound(bytes.size()));
    const usize size = ZSTD_compress(compressed.data(), compressed.size(), bytes.data(), bytes.size(),
                                     static_cast<int>(level));
    if (ZSTD_isError(size) != 0)
    {
        logError("Cannot compress {} bytes: {}", bytes.size(), ZSTD_getErrorName(size));
        return std::nullopt;
    }
    compressed.resize(size);
    shrinkToFit(compressed);
    return compressed;
}

bool decompress(std::span<const std::byte> compressed, std::span<std::byte> bytes)
{
    KAY_PROFILE_ZONE("Decompress");
    // ZSTD_decompress returns the size it wrote, or an error, which is larger than any size.
    return ZSTD_decompress(bytes.data(), bytes.size(), compressed.data(), compressed.size()) == bytes.size();
}

} // namespace kay::io
