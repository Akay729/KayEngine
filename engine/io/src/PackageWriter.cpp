// SPDX-License-Identifier: MIT
#include "kay/io/PackageWriter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "PackageFormat.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::io
{
namespace
{

// A block is stored as it is unless zstd saves at least one byte in 50: textures and meshes are compressed
// already, and reading them again through zstd would only cost time.
constexpr usize kMinSavedFraction = 50;

struct PackedFile
{
    std::string path;
    u64 size = 0;
    u32 firstBlock = 0;
};

[[nodiscard]] bool isWorthwhile(usize storedSize, usize size)
{
    return storedSize + size / kMinSavedFraction < size;
}

// `block` compressed; empty when it is to be stored as it is; nullopt (logged) without memory.
[[nodiscard]] std::optional<std::vector<std::byte>> pack(std::span<const std::byte> block, i32 level)
{
    // The fast level first: what it cannot make smaller, the high ones cannot either, and they take a hundred
    // times longer to find out.
    std::optional<std::vector<std::byte>> packed = compress(block, std::min(level, kFastCompressionLevel));
    if (!packed || !isWorthwhile(packed->size(), block.size()))
    {
        return packed ? std::optional(std::vector<std::byte>()) : std::nullopt;
    }
    if (level > kFastCompressionLevel)
    {
        std::optional<std::vector<std::byte>> smaller = compress(block, level);
        if (!smaller || smaller->size() < packed->size())
        {
            return smaller;
        }
    }
    return packed;
}

template <typename T>
void append(std::vector<std::byte>& bytes, const T& record)
{
    const auto raw = std::as_bytes(std::span(&record, 1));
    bytes.insert(bytes.end(), raw.begin(), raw.end());
}

} // namespace

struct PackageWriter::State
{
    // Writes at the end of the file. The stream remembers a failure, and finish looks at it.
    void write(std::span<const std::byte> bytes)
    {
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        position += bytes.size();
    }

    [[nodiscard]] bool failed(std::string_view what)
    {
        logError("Cannot write the package '{}': {}", toUtf8String(path), what);
        broken = true;
        return false;
    }

    std::filesystem::path path;
    std::filesystem::path temporary;
    JobSystem* jobs = nullptr;
    i32 level = kMaxCompressionLevel;
    std::ofstream file;
    u64 position = 0;
    std::vector<PackedFile> files;
    std::vector<PackageBlockRecord> blocks;
    bool broken = false;
    bool finished = false;
};

PackageWriter::PackageWriter(std::unique_ptr<State> state) : m_state(std::move(state)) {}
PackageWriter::PackageWriter(PackageWriter&& other) noexcept = default;

PackageWriter& PackageWriter::operator=(PackageWriter&& other) noexcept
{
    std::swap(m_state, other.m_state); // `other` removes what was written here
    return *this;
}

PackageWriter::~PackageWriter()
{
    if (m_state != nullptr && !m_state->finished)
    {
        m_state->file.close();
        std::error_code error;
        std::filesystem::remove(m_state->temporary, error);
    }
}

std::optional<PackageWriter> PackageWriter::create(const std::filesystem::path& path, JobSystem& jobs,
                                                   i32 level)
{
    auto state = std::make_unique<State>();
    state->path = path;
    state->temporary = path;
    state->temporary += ".tmp";
    state->jobs = &jobs;
    state->level = level;
    state->file.open(state->temporary, std::ios::binary | std::ios::trunc);
    if (!state->file.is_open())
    {
        logError("Cannot open '{}' for writing", toUtf8String(state->temporary));
        return std::nullopt;
    }
    const std::array<std::byte, sizeof(PackageHeader)> room{}; // for the header, which finish writes
    state->write(room);
    return PackageWriter(std::move(state));
}

bool PackageWriter::add(std::string_view path, std::span<const std::byte> bytes)
{
    KAY_PROFILE_ZONE("Add to package");
    State& state = *m_state;
    KAY_ASSERT_MSG(!state.finished, "PackageWriter::add: after finish");
    if (state.broken)
    {
        return false; // logged when it broke
    }
    if (!isPackagePath(path))
    {
        return state.failed(std::format("'{}' is not a path for a package", path));
    }
    const auto blockCount = static_cast<usize>(packageBlockCount(bytes.size()));
    if (blockCount > std::numeric_limits<u32>::max() - state.blocks.size())
    {
        return state.failed("it has too many blocks");
    }
    const auto blockBytes = [bytes](usize block)
    {
        return bytes.subspan(block * kPackageBlockSize, packageBlockSize(bytes.size(), block));
    };
    std::vector<std::vector<std::byte>> packed(blockCount);
    std::atomic<bool> complete = true;
    state.jobs->parallelFor(static_cast<u32>(blockCount), 1,
                            [&](u32 begin, u32 end, u32)
                            {
                                for (u32 i = begin; i < end; ++i)
                                {
                                    std::optional<std::vector<std::byte>> block =
                                        pack(blockBytes(i), state.level);
                                    if (!block)
                                    {
                                        complete = false;
                                        continue;
                                    }
                                    packed[i] = std::move(*block);
                                }
                            });
    if (!complete)
    {
        return state.failed(std::format("'{}' cannot be compressed", path));
    }

    static constexpr std::array<std::byte, kPackageAlignment> kPadding{};
    state.write(std::span(kPadding).first((kPackageAlignment - state.position % kPackageAlignment) %
                                          kPackageAlignment));
    state.files.push_back({std::string(path), bytes.size(), static_cast<u32>(state.blocks.size())});
    for (usize i = 0; i < blockCount; ++i)
    {
        const std::span<const std::byte> stored =
            packed[i].empty() ? blockBytes(i) : std::span<const std::byte>(packed[i]);
        PackageBlockRecord record;
        record.offset = state.position;
        record.hash = hash64(stored);
        record.storedSize = static_cast<u32>(stored.size());
        state.blocks.push_back(record);
        state.write(stored);
    }
    return state.file.good() || state.failed("the disk refuses it");
}

bool PackageWriter::finish()
{
    KAY_PROFILE_ZONE("Finish package");
    State& state = *m_state;
    KAY_ASSERT_MSG(!state.finished, "PackageWriter::finish: called twice");
    if (state.broken)
    {
        return false; // logged when it broke
    }
    std::ranges::sort(state.files, {}, &PackedFile::path);
    const auto twice = std::ranges::adjacent_find(state.files, {}, &PackedFile::path);
    if (twice != state.files.end())
    {
        return state.failed(std::format("'{}' is there twice", twice->path));
    }
    std::vector<std::byte> index;
    PackageIndexHeader indexHeader;
    indexHeader.fileCount = static_cast<u32>(state.files.size());
    indexHeader.blockCount = static_cast<u32>(state.blocks.size());
    std::string paths;
    for (const PackedFile& file : state.files)
    {
        paths += file.path;
    }
    if (paths.size() > kMaxPackageIndexSize)
    {
        return state.failed("it has too many files");
    }
    indexHeader.pathsSize = static_cast<u32>(paths.size());
    append(index, indexHeader);
    u32 pathOffset = 0;
    for (const PackedFile& file : state.files)
    {
        PackageFileRecord record;
        record.size = file.size;
        record.firstBlock = file.firstBlock;
        record.pathOffset = pathOffset;
        record.pathSize = static_cast<u32>(file.path.size());
        pathOffset += record.pathSize;
        append(index, record);
    }
    for (const PackageBlockRecord& block : state.blocks)
    {
        append(index, block);
    }
    const std::span<const std::byte> pathBytes = std::as_bytes(std::span(paths));
    index.insert(index.end(), pathBytes.begin(), pathBytes.end());
    if (index.size() > kMaxPackageIndexSize)
    {
        return state.failed("it has too many files");
    }
    const std::optional<std::vector<std::byte>> packedIndex = compress(index, state.level);
    if (!packedIndex)
    {
        return state.failed("its index cannot be compressed");
    }
    // Stored as it is when zstd does not make it smaller, like the blocks: the same size would tell the
    // reader that it is not compressed.
    const std::span<const std::byte> storedIndex =
        packedIndex->size() < index.size() ? std::span<const std::byte>(*packedIndex) : index;

    PackageHeader header;
    header.indexOffset = state.position;
    header.indexStoredSize = storedIndex.size();
    header.indexSize = index.size();
    header.indexHash = hash64(storedIndex);
    header.fileSize = state.position + storedIndex.size();
    header.headerHash =
        hash64(std::as_bytes(std::span(&header, 1)).first(offsetof(PackageHeader, headerHash)));
    state.write(storedIndex);
    state.file.seekp(0);
    state.write(std::as_bytes(std::span(&header, 1)));
    // Closed explicitly, so that a failure of the final flush (a full disk) is detected too.
    state.file.close();
    if (!state.file)
    {
        return state.failed("the disk refuses it");
    }
    if (!replaceFile(state.path, state.temporary))
    {
        state.broken = true;
        return false; // logged
    }
    state.finished = true;
    return true;
}

} // namespace kay::io
