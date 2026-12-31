// SPDX-License-Identifier: MIT
#pragma once

// Lossless compression, with zstd: what the cooked files hold on the disk. Blocks that stand alone, whose
// size once decompressed is written somewhere else, in the table of the file.

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"

namespace kay::io
{

// From 1 to 19: a higher level takes longer to compress and makes less of the same bytes. All of them take
// the same time to decompress.
inline constexpr i32 kFastCompressionLevel = 3;
inline constexpr i32 kDefaultCompressionLevel = 9;
inline constexpr i32 kMaxCompressionLevel = 19;

// `bytes` compressed, as one zstd frame. nullopt, after logging why, only when there is no memory for it.
[[nodiscard]] std::optional<std::vector<std::byte>> compress(std::span<const std::byte> bytes,
                                                             i32 level = kDefaultCompressionLevel);

// Decompresses what compress gave into `bytes`, which has exactly the size of the original. False, without
// logging, for anything else: a block that is damaged, cut short or of another size. `bytes` then holds
// nothing useful, and nothing was written outside of it.
[[nodiscard]] bool decompress(std::span<const std::byte> compressed, std::span<std::byte> bytes);

} // namespace kay::io
