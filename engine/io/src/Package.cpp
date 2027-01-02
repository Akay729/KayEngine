// SPDX-License-Identifier: MIT
#include "kay/io/Package.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <utility>

#include "PackageFormat.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Hash.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/Compression.h"

namespace kay::io
{
namespace
{

template <typename T>
[[nodiscard]] T readRecord(std::span<const std::byte> bytes, usize offset)
{
    T record;
    std::memcpy(&record, bytes.data() + offset, sizeof(T));
    return record;
}

// A block as it is stored into `bytes`, which has its size. Both can be the same bytes, when it is stored as
// it is and has been read in its place.
[[nodiscard]] bool unpack(std::span<const std::byte> stored, u64 hash, std::span<std::byte> bytes)
{
    if (hash64(stored) != hash)
    {
        return false;
    }
    if (stored.size() != bytes.size())
    {
        return decompress(stored, bytes);
    }
    if (stored.data() != bytes.data())
    {
        std::ranges::copy(stored, bytes.begin());
    }
    return true;
}

} // namespace

StoredFile::StoredFile(std::string name, std::unique_ptr<std::byte[]> stored, usize storedSize)
    : m_name(std::move(name)), m_stored(std::move(stored)), m_storedSize(storedSize), m_size(storedSize)
{
}

StoredFile::StoredFile(std::string name, std::unique_ptr<std::byte[]> stored, usize storedSize,
                       std::vector<Block> blocks, usize size)
    : m_name(std::move(name)), m_stored(std::move(stored)), m_storedSize(storedSize),
      m_blocks(std::move(blocks)), m_size(size)
{
    if (std::ranges::any_of(m_blocks, [](const Block& block) { return block.storedSize != block.size; }))
    {
        // Not cleared: every byte is written by its block, on the thread that unpacks it.
        m_unpacked = std::make_unique_for_overwrite<std::byte[]>(m_size);
    }
}

bool StoredFile::unpackBlock(u32 index)
{
    KAY_PROFILE_ZONE("Unpack block");
    const Block& block = m_blocks[index];
    const std::span<const std::byte> stored(m_stored.get() + block.storedOffset, block.storedSize);
    const usize offset = usize{index} * kPackageBlockSize;
    const bool good = m_unpacked != nullptr
                          ? unpack(stored, block.hash, std::span(m_unpacked.get() + offset, block.size))
                          : hash64(stored) == block.hash;
    if (!good)
    {
        logError("Cannot read {}: it is damaged from byte {} on", m_name, offset);
    }
    return good;
}

std::span<const std::byte> StoredFile::bytes() const
{
    return {m_unpacked != nullptr ? m_unpacked.get() : m_stored.get(), m_size};
}

std::optional<Package> Package::open(const std::filesystem::path& path)
{
    KAY_PROFILE_ZONE("Open package");
    std::optional<ReadOnlyFile> file = ReadOnlyFile::open(path);
    if (!file)
    {
        return std::nullopt; // open has logged why
    }
    const auto refuse = [&path](std::string_view why) -> std::optional<Package>
    {
        logError("Cannot read the package '{}': {}", toUtf8String(path), why);
        return std::nullopt;
    };
    std::array<std::byte, sizeof(PackageHeader)> start{};
    if (file->size() < start.size())
    {
        return refuse("it is not a package");
    }
    if (!file->read(0, start))
    {
        return std::nullopt; // logged
    }
    const auto header = readRecord<PackageHeader>(start, 0);
    if (header.magic != kPackageMagic)
    {
        return refuse("it is not a package");
    }
    if (header.version != kPackageVersion)
    {
        return refuse(std::format("it has the version {} of the format, and this engine reads the {}",
                                  header.version, kPackageVersion));
    }
    if (header.headerHash != hash64(std::span(start).first(offsetof(PackageHeader, headerHash))))
    {
        return refuse("its header is damaged");
    }
    if (header.fileSize != file->size())
    {
        return refuse(std::format("it has {} bytes instead of {}", file->size(), header.fileSize));
    }
    if (header.indexOffset < sizeof(PackageHeader) || header.indexOffset > header.fileSize ||
        header.indexStoredSize != header.fileSize - header.indexOffset ||
        header.indexSize > kMaxPackageIndexSize || header.indexStoredSize > kMaxPackageIndexSize)
    {
        return refuse("its index is outside the file");
    }
    std::vector<std::byte> stored(static_cast<usize>(header.indexStoredSize));
    if (!file->read(header.indexOffset, stored))
    {
        return std::nullopt; // logged
    }
    std::vector<std::byte> index(static_cast<usize>(header.indexSize));
    if (!unpack(stored, header.indexHash, index))
    {
        return refuse("its index is damaged");
    }
    Package package(std::move(*file));
    if (!package.readIndex(index, header.indexOffset))
    {
        // The hash says that this is how it was written: by a program with a mistake.
        return refuse("its index makes no sense");
    }
    return package;
}

bool Package::readIndex(std::span<const std::byte> index, u64 indexOffset)
{
    if (index.size() < sizeof(PackageIndexHeader))
    {
        return false;
    }
    const auto header = readRecord<PackageIndexHeader>(index, 0);
    const u64 blocksOffset = sizeof(PackageIndexHeader) + u64{header.fileCount} * sizeof(PackageFileRecord);
    const u64 pathsOffset = blocksOffset + u64{header.blockCount} * sizeof(PackageBlockRecord);
    if (pathsOffset + header.pathsSize != index.size())
    {
        return false;
    }
    m_blocks.reserve(header.blockCount);
    for (u32 i = 0; i < header.blockCount; ++i)
    {
        const auto record = readRecord<PackageBlockRecord>(index, static_cast<usize>(blocksOffset) +
                                                                      i * sizeof(PackageBlockRecord));
        if (record.storedSize == 0 || record.offset < sizeof(PackageHeader) || record.offset > indexOffset ||
            record.storedSize > indexOffset - record.offset)
        {
            return false;
        }
        m_blocks.push_back({record.offset, record.hash, record.storedSize});
    }
    m_files.reserve(header.fileCount);
    for (u32 i = 0; i < header.fileCount; ++i)
    {
        const auto record =
            readRecord<PackageFileRecord>(index, sizeof(PackageIndexHeader) + i * sizeof(PackageFileRecord));
        if (record.pathOffset > header.pathsSize || record.pathSize > header.pathsSize - record.pathOffset)
        {
            return false;
        }
        std::string path(reinterpret_cast<const char*>(index.data()) + static_cast<usize>(pathsOffset) +
                             record.pathOffset,
                         record.pathSize);
        // In order, and so without two of the same path: find relies on it.
        if (!isPackagePath(path) || (!m_files.empty() && path <= m_files.back().path))
        {
            return false;
        }
        const u64 blockCount = packageBlockCount(record.size);
        if (record.firstBlock > m_blocks.size() || blockCount > m_blocks.size() - record.firstBlock)
        {
            return false;
        }
        for (u64 block = 0; block < blockCount; ++block)
        {
            const Block& here = m_blocks[static_cast<usize>(record.firstBlock + block)];
            const Block* const before = block > 0 ? &here - 1 : nullptr;
            if (here.storedSize > packageBlockSize(record.size, block) ||
                (before != nullptr && here.offset != before->offset + before->storedSize))
            {
                return false;
            }
        }
        m_files.push_back({std::move(path), record.size, record.firstBlock});
    }
    return true;
}

const Package::File* Package::find(std::string_view path) const
{
    const auto found = std::ranges::lower_bound(m_files, path, {}, &File::path);
    return found != m_files.end() && found->path == path ? &*found : nullptr;
}

std::span<const Package::File> Package::filesIn(std::string_view folder) const
{
    if (folder.empty())
    {
        return m_files;
    }
    const std::string prefix = std::format("{}/", folder);
    const auto first = std::ranges::lower_bound(m_files, prefix, {}, &File::path);
    const auto last = std::find_if(first, m_files.end(),
                                   [&prefix](const File& file) { return !file.path.starts_with(prefix); });
    return {first, last};
}

std::optional<std::vector<std::byte>> Package::read(const File& file, u64 offset, usize size) const
{
    KAY_ASSERT_MSG(offset <= file.size && size <= file.size - offset, "Package::read: outside the file");
    std::vector<std::byte> bytes(size);
    if (size == 0)
    {
        return bytes;
    }
    std::vector<std::byte> stored; // a block that is compressed, as it is on the disk
    std::vector<std::byte> whole;  // a block of which only a part is wanted
    const u64 last = (offset + size - 1) / kPackageBlockSize;
    for (u64 index = offset / kPackageBlockSize; index <= last; ++index)
    {
        const Block& block = m_blocks[static_cast<usize>(file.firstBlock + index)];
        const u64 start = index * kPackageBlockSize;
        const u32 blockSize = packageBlockSize(file.size, index);
        const u64 from = std::max(start, offset);
        const u64 to = std::min(start + blockSize, offset + size);
        const std::span<std::byte> wanted =
            std::span(bytes).subspan(static_cast<usize>(from - offset), static_cast<usize>(to - from));
        const bool isWhole = wanted.size() == blockSize;
        whole.resize(isWhole ? 0 : blockSize);
        const std::span<std::byte> target = isWhole ? wanted : std::span(whole);
        const bool isCompressed = block.storedSize != blockSize;
        stored.resize(isCompressed ? block.storedSize : 0);
        const std::span<std::byte> read = isCompressed ? std::span(stored) : target;
        if (!m_file.read(block.offset, read))
        {
            return std::nullopt; // logged
        }
        if (!unpack(read, block.hash, target))
        {
            logError("Cannot read '{}' of the package '{}': it is damaged from byte {} on", file.path,
                     toUtf8String(m_file.path()), start);
            return std::nullopt;
        }
        if (!isWhole)
        {
            std::ranges::copy(target.subspan(static_cast<usize>(from - start), wanted.size()),
                              wanted.begin());
        }
    }
    return bytes;
}

std::optional<StoredFile> Package::readStored(const File& file, std::string name, u64 startBytes) const
{
    const bool isWhole = startBytes == 0 || startBytes >= file.size;
    const auto blockCount = static_cast<usize>(packageBlockCount(isWhole ? file.size : startBytes));
    const std::span<const Block> blocks = std::span(m_blocks).subspan(file.firstBlock, blockCount);
    std::vector<StoredFile::Block> stored;
    stored.reserve(blockCount);
    usize storedSize = 0;
    for (usize i = 0; i < blockCount; ++i)
    {
        stored.push_back({blocks[i].hash, storedSize, blocks[i].storedSize, packageBlockSize(file.size, i)});
        storedSize += blocks[i].storedSize;
    }
    auto bytes = std::make_unique_for_overwrite<std::byte[]>(storedSize);
    if (blockCount > 0 && !m_file.read(blocks.front().offset, std::span(bytes.get(), storedSize)))
    {
        return std::nullopt; // logged
    }
    const u64 size = std::min(file.size, u64{blockCount} * kPackageBlockSize);
    return StoredFile(std::move(name), std::move(bytes), storedSize, std::move(stored),
                      static_cast<usize>(size));
}

} // namespace kay::io
