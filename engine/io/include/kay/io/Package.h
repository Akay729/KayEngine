// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/ReadOnlyFile.h"
#include "kay/core/Types.h"

namespace kay::io
{

// A file as it is on the disk, read by one thread and unpacked by others: a file of a package is made of
// blocks, each compressed on its own. One from a folder has no blocks: its bytes are ready.
//
//     std::optional<StoredFile> file = files.readStored("content:/scenes/room.kscene"); // waits for the disk
//     for (u32 block = 0; block < file->blockCount(); ++block) { ... file->unpackBlock(block) ... } // the
//     CPU use(file->bytes());
class StoredFile
{
public:
    struct Block
    {
        u64 hash = 0;
        usize storedOffset = 0; // in the bytes read from the disk
        u32 storedSize = 0;
        u32 size = 0; // the same as storedSize when it is not compressed
    };

    // `stored` holds the `storedSize` bytes read from the disk. Without blocks, they are the file.
    StoredFile(std::string name, std::unique_ptr<std::byte[]> stored, usize storedSize);
    StoredFile(std::string name, std::unique_ptr<std::byte[]> stored, usize storedSize,
               std::vector<Block> blocks, usize size);

    // How many bytes came from the disk.
    [[nodiscard]] usize storedSize() const { return m_storedSize; }
    // How many this object holds: those, and the ones they are decompressed into.
    [[nodiscard]] usize memoryBytes() const { return m_storedSize + (m_unpacked != nullptr ? m_size : 0); }
    [[nodiscard]] u32 blockCount() const { return static_cast<u32>(m_blocks.size()); }

    // Checks a block and decompresses it. Any thread, several at once, each block once. False, after logging
    // an Error, when it is damaged: bytes() then holds nothing useful.
    [[nodiscard]] bool unpackBlock(u32 block);

    // The file, once every block is unpacked.
    [[nodiscard]] std::span<const std::byte> bytes() const;

private:
    std::string m_name;
    std::unique_ptr<std::byte[]> m_stored;
    usize m_storedSize = 0;
    std::vector<Block> m_blocks;
    std::unique_ptr<std::byte[]> m_unpacked; // nullptr when the bytes of the disk are the file
    usize m_size = 0;
};

// Many files in one (.kpak), compressed, made by PackageWriter: reading a game from one package opens one
// file instead of thousands, and what loads together is close on the disk. A program mounts it with
// FileSystem::mountPackage and reads its files like those of a folder; this class is what is behind.
//
// The file stays open. Any thread can read, several at once. What the package holds is checked against its
// hashes, so a damaged one is refused, when it is opened or at the block that is damaged.
class Package
{
public:
    struct File
    {
        std::string path; // "scenes/room.glb", in UTF-8
        u64 size = 0;
        u32 firstBlock = 0;
    };

    // Reads the index. nullopt, after logging why, when the file is not there, is not a package of the
    // version this engine reads, or is damaged.
    [[nodiscard]] static std::optional<Package> open(const std::filesystem::path& path);

    // In the order of their paths.
    [[nodiscard]] std::span<const File> files() const { return m_files; }
    // nullptr when it is not there.
    [[nodiscard]] const File* find(std::string_view path) const;
    // Those inside `folder` and its folders, all of them for "": empty when the package has no such folder.
    [[nodiscard]] std::span<const File> filesIn(std::string_view folder) const;

    // `size` bytes from `offset`, which are inside `file` (assert): only the blocks they are in are read.
    [[nodiscard]] std::optional<std::vector<std::byte>> read(const File& file, u64 offset, usize size) const;
    // The file, to be unpacked: whole, or only the blocks with its first `startBytes`, when they are not 0.
    // `name` is what the log calls it.
    [[nodiscard]] std::optional<StoredFile> readStored(const File& file, std::string name,
                                                       u64 startBytes = 0) const;

private:
    struct Block
    {
        u64 offset = 0;
        u64 hash = 0;
        u32 storedSize = 0;
    };

    explicit Package(ReadOnlyFile file) : m_file(std::move(file)) {}
    // Fills the lists from the index, decompressed; false when something in it makes no sense.
    [[nodiscard]] bool readIndex(std::span<const std::byte> index, u64 indexOffset);

    ReadOnlyFile m_file;
    std::vector<File> m_files;
    std::vector<Block> m_blocks;
};

} // namespace kay::io
