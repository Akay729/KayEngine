// SPDX-License-Identifier: MIT
#pragma once

// The cooked images are KTX2 files (Khronos, "KTX File Format Specification", version 2.0), which other tools
// open too: 2D textures in the formats of PixelFormat, with their mipmaps, each compressed with zstd. This is
// the part of the format that the engine needs, and the reader takes nothing else: kay::import::writeKtx2
// writes these files.
//
// Two entries of the key/value data are the engine's own: what the file was made from, and the hash of
// everything else in the file. A file without them is refused.

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

namespace kay::assets
{

inline constexpr std::array<u8, 12> kKtx2Identifier = {0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32,
                                                       0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};
inline constexpr u32 kKtx2Zstandard = 2; // Ktx2Header::supercompressionScheme

// The start of a file. After it, the Ktx2Level of each level, the data format descriptor, the key/value data
// and the levels, from the smallest.
struct Ktx2Header
{
    std::array<u8, 12> identifier = kKtx2Identifier;
    u32 vkFormat = 0; // a value of VkFormat
    u32 typeSize = 1;
    u32 pixelWidth = 0;
    u32 pixelHeight = 0;
    u32 pixelDepth = 0; // these two are 0 for a 2D texture
    u32 layerCount = 0;
    u32 faceCount = 1;
    u32 levelCount = 0;
    u32 supercompressionScheme = kKtx2Zstandard;
    u32 dfdByteOffset = 0; // from the start of the file, like the others
    u32 dfdByteLength = 0;
    u32 kvdByteOffset = 0;
    u32 kvdByteLength = 0;
    u64 sgdByteOffset = 0; // no global data
    u64 sgdByteLength = 0;
};
static_assert(sizeof(Ktx2Header) == 80 && std::is_trivially_copyable_v<Ktx2Header>);

struct Ktx2Level
{
    u64 byteOffset = 0;
    u64 byteLength = 0; // compressed
    u64 uncompressedByteLength = 0;
};
static_assert(sizeof(Ktx2Level) == 24 && std::is_trivially_copyable_v<Ktx2Level>);

// The VkFormat of an image. BC4 and BC5 hold numbers only: ColorSpace::Linear.
[[nodiscard]] u32 ktx2Format(PixelFormat format, ColorSpace colorSpace);

// The entries of the engine, each a hash of 32 hexadecimal digits: Ktx2Writer.cpp and Ktx2.cpp only.
inline constexpr std::string_view kKtx2HashKey = "KayHash";
inline constexpr std::string_view kKtx2SourceKey = "KayKey";
// The hash of `file` without `hash`, the 32 digits of kKtx2HashKey, which are inside it.
[[nodiscard]] Hash128 ktx2ContentHash(std::span<const std::byte> file, std::span<const std::byte> hash);

// No limit for readKtx2.
inline constexpr u32 kAnyImageSize = 0xFFFF'FFFFu;

// Reads a file made by kay::import::writeKtx2. The levels larger than `maxSize` on either side are left out,
// without decompressing them, but for the last. nullopt, after logging why with `name`, for anything else: a
// file that is damaged, or a KTX2 of another kind.
[[nodiscard]] std::optional<Image> readKtx2(std::span<const std::byte> file, std::string_view name,
                                            u32 maxSize = kAnyImageSize);

// What a file has, from its first bytes: for who reads only some of its levels.
struct Ktx2Layout
{
    u32 width = 0;
    u32 height = 0;
    PixelFormat format = PixelFormat::Rgba8;
    ColorSpace colorSpace = ColorSpace::Srgb;
    // Where each level ends in the file, from the largest. The smaller ones come before it: the first
    // ends[level] bytes of the file hold the level and all of them.
    std::vector<u64> ends;

    [[nodiscard]] bool operator==(const Ktx2Layout& other) const = default;
};

// The layout of a file made by kay::import::writeKtx2, from its `start`: the first kilobyte is enough.
// Without the whole file its hash cannot be checked, here and in readKtx2Levels; a package checks its own
// blocks (io::Package). nullopt, after logging why with `name`, as readKtx2.
[[nodiscard]] std::optional<Ktx2Layout> readKtx2Layout(std::span<const std::byte> start,
                                                       std::string_view name);
// The image from `level` on, from a `start` that has the level.
[[nodiscard]] std::optional<Image> readKtx2Levels(std::span<const std::byte> start, std::string_view name,
                                                  u32 level);

// What the file was made from (kKtx2SourceKey), from its first bytes, without checking the rest. nullopt when
// it is not there.
[[nodiscard]] std::optional<Hash128> ktx2Key(std::span<const std::byte> start);

} // namespace kay::assets
