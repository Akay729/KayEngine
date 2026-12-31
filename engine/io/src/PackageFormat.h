// SPDX-License-Identifier: MIT
#pragma once

// A package (.kpak) as it is on the disk, for Package.cpp, which reads it, and PackageWriter.cpp. Every
// number is little-endian.
//
//     PackageHeader
//     the blocks of the files, in the order in which they were added; each file starts at a multiple of
//         kPackageAlignment, and its blocks follow one another without gaps
//     the index, compressed with zstd: PackageIndexHeader, the PackageFileRecord of every file in the order
//     of
//         the paths, every PackageBlockRecord, the characters of the paths
//
// A file is cut into blocks of kPackageBlockSize bytes, but for the last one, which has what is left. Each is
// a zstd frame of its own, so that several threads decompress a file and a part of it is read alone. A block
// that zstd does not make smaller is stored as it is: storedSize is then its size.
//
// A change here needs a new kPackageVersion.

#include <bit>
#include <cstddef>
#include <span>
#include <string_view>
#include <type_traits>

#include "kay/core/Types.h"

namespace kay::io
{

static_assert(std::endian::native == std::endian::little, "packages are little-endian");

inline constexpr u32 kPackageMagic = 0x4B41504B; // "KPAK"
inline constexpr u32 kPackageVersion = 1;
inline constexpr u32 kPackageBlockSize = 256 * 1024;
inline constexpr u64 kPackageAlignment = 4096;
// Decompressed: about two million blocks, half a terabyte of content. A larger one is not an index.
inline constexpr u64 kMaxPackageIndexSize = 64ull * 1024 * 1024;

struct PackageHeader
{
    u32 magic = kPackageMagic;
    u32 version = kPackageVersion;
    u64 fileSize = 0; // of the whole package: a copy cut short is found at once
    u64 indexOffset = 0;
    u64 indexStoredSize = 0;
    u64 indexSize = 0; // decompressed
    u64 indexHash = 0; // hash64 of the index as it is stored
    u64 reserved = 0;
    u64 headerHash = 0; // hash64 of what comes before
};

struct PackageIndexHeader
{
    u32 fileCount = 0;
    u32 blockCount = 0;
    u32 pathsSize = 0;
    u32 reserved = 0;
};

struct PackageFileRecord
{
    u64 size = 0;
    u32 firstBlock = 0;
    u32 pathOffset = 0;
    u32 pathSize = 0;
    u32 reserved = 0;
};

struct PackageBlockRecord
{
    u64 offset = 0;
    u64 hash = 0; // hash64 of the block as it is stored
    u32 storedSize = 0;
    u32 reserved = 0;
};

static_assert(sizeof(PackageHeader) == 64 && std::is_trivially_copyable_v<PackageHeader>);
static_assert(sizeof(PackageIndexHeader) == 16 && std::is_trivially_copyable_v<PackageIndexHeader>);
static_assert(sizeof(PackageFileRecord) == 24 && std::is_trivially_copyable_v<PackageFileRecord>);
static_assert(sizeof(PackageBlockRecord) == 24 && std::is_trivially_copyable_v<PackageBlockRecord>);

[[nodiscard]] constexpr u64 packageBlockCount(u64 fileSize)
{
    return fileSize / kPackageBlockSize + (fileSize % kPackageBlockSize != 0 ? 1 : 0);
}

// The size, decompressed, of the block `block` of a file of `fileSize` bytes.
[[nodiscard]] constexpr u32 packageBlockSize(u64 fileSize, u64 block)
{
    const u64 left = fileSize - block * kPackageBlockSize;
    return left < kPackageBlockSize ? static_cast<u32>(left) : kPackageBlockSize;
}

// Whether `path` can be that of a file in a package: "scenes/room.glb", as FileSystem writes it once it has
// taken "." and ".." away.
[[nodiscard]] constexpr bool isPackagePath(std::string_view path)
{
    if (path.find_first_of(std::string_view("\\:\0", 3)) != std::string_view::npos)
    {
        return false;
    }
    while (true)
    {
        const usize slash = path.find('/');
        const std::string_view part = path.substr(0, slash);
        if (part.empty() || part == "." || part == "..")
        {
            return false;
        }
        if (slash == std::string_view::npos)
        {
            return true;
        }
        path.remove_prefix(slash + 1);
    }
}

} // namespace kay::io
