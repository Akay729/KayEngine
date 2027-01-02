// SPDX-License-Identifier: MIT
// The package: what PackageWriter writes, Package and FileSystem read back, and refuse when it is damaged.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "PackageFormat.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/io/Compression.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Package.h"
#include "kay/io/PackageWriter.h"

using kay::u32;
using kay::u64;
using kay::usize;
using kay::io::DirectoryEntry;
using kay::io::FileInfo;
using kay::io::FileSystem;
using kay::io::Package;
using kay::io::PackageHeader;
using kay::io::PackageWriter;
using kay::io::StoredFile;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

using Bytes = std::vector<std::byte>;
using Files = std::vector<std::pair<std::string, Bytes>>;

constexpr usize kBlock = kay::io::kPackageBlockSize;

// Bytes that zstd makes much smaller.
[[nodiscard]] Bytes softBytes(usize size)
{
    Bytes bytes(size);
    for (usize i = 0; i < size; ++i)
    {
        bytes[i] = static_cast<std::byte>((i / 7) % 50);
    }
    return bytes;
}

// Bytes that zstd cannot make smaller.
[[nodiscard]] Bytes hardBytes(usize size, u32 seed = 1)
{
    std::mt19937 random(seed);
    Bytes bytes(size);
    std::ranges::generate(bytes, [&random] { return static_cast<std::byte>(random() & 0xFF); });
    return bytes;
}

[[nodiscard]] Bytes textBytes(std::string_view text)
{
    const auto bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

[[nodiscard]] Files someFiles()
{
    Bytes mixed = softBytes(kBlock); // one block that zstd makes smaller, one that it does not, a short one
    const Bytes hard = hardBytes(kBlock);
    mixed.insert(mixed.end(), hard.begin(), hard.end());
    mixed.insert(mixed.end(), 1000, std::byte{3});
    return {{"scenes/room.txt", textBytes("room")},
            {"empty", {}},
            {"a.txt", textBytes("0123456789")},
            {"scenes/big/soft.bin", softBytes(3 * kBlock + 17)},
            {"scenes/big/hard.bin", hardBytes(2 * kBlock)},
            {"scenes/mixed.bin", mixed},
            {"one-block", softBytes(kBlock)},
            {"scenes-2/x", textBytes("x")}};
}

[[nodiscard]] bool writePackage(const std::filesystem::path& path, const Files& files,
                                kay::i32 level = kay::io::kFastCompressionLevel)
{
    kay::JobSystemDesc desc;
    desc.threadCount = 3;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    std::optional<PackageWriter> writer = PackageWriter::create(path, *jobs, level);
    REQUIRE(writer.has_value());
    for (const auto& [name, bytes] : files)
    {
        if (!writer->add(name, bytes))
        {
            return false;
        }
    }
    return writer->finish();
}

[[nodiscard]] std::optional<Bytes> unpack(std::optional<StoredFile> stored)
{
    REQUIRE(stored.has_value());
    // From the last: the order does not matter.
    for (u32 block = stored->blockCount(); block-- > 0;)
    {
        if (!stored->unpackBlock(block))
        {
            return std::nullopt;
        }
    }
    const std::span<const std::byte> bytes = stored->bytes();
    return Bytes(bytes.begin(), bytes.end());
}

template <typename T>
[[nodiscard]] T recordAt(std::span<const std::byte> bytes, usize offset)
{
    T record;
    std::memcpy(&record, bytes.data() + offset, sizeof(T));
    return record;
}

// Reads all of a package that may be wrong; whatever it holds, nothing may crash. How many files were good.
usize readEverything(const Package& package)
{
    usize good = 0;
    for (const Package::File& file : package.files())
    {
        if (file.size < 64 * kBlock && package.read(file, 0, static_cast<usize>(file.size)))
        {
            ++good;
        }
    }
    return good;
}

} // namespace

TEST_CASE("io::Package: what the writer adds is read back, whole, in parts and unpacked by blocks")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "test.kpak";
    const Files files = someFiles();
    REQUIRE(writePackage(path, files));
    CHECK_FALSE(std::filesystem::exists(scratch.path() / "test.kpak.tmp"));

    const std::optional<Package> package = Package::open(path);
    REQUIRE(package.has_value());
    REQUIRE(package->files().size() == files.size());
    CHECK(std::ranges::is_sorted(package->files(), {}, &Package::File::path));
    CHECK(package->find("scenes") == nullptr);
    CHECK(package->find("scenes/roo") == nullptr);
    CHECK(package->filesIn("scenes").size() == 4);
    CHECK(package->filesIn("scenes/big").size() == 2);
    CHECK(package->filesIn("scen").empty());
    CHECK(package->filesIn("").size() == files.size());
    for (const auto& [name, bytes] : files)
    {
        CAPTURE(name);
        const Package::File* const file = package->find(name);
        REQUIRE(file != nullptr);
        CHECK(file->size == bytes.size());
        CHECK((package->read(*file, 0, bytes.size()) == bytes));
        CHECK((unpack(package->readStored(*file, name)) == bytes));
        // The start alone: the blocks that it is in.
        for (const usize start : {usize{1}, kBlock - 1, kBlock, kBlock + 1, 10 * kBlock})
        {
            CAPTURE(start);
            const auto part = unpack(package->readStored(*file, name, start));
            REQUIRE(part.has_value());
            CHECK(part->size() == std::min(bytes.size(), (start + kBlock - 1) / kBlock * kBlock));
            CHECK(std::ranges::equal(*part, std::span(bytes).first(part->size())));
        }
        // Parts that start and end inside a block, on its edges, and over several.
        for (const usize offset : {usize{0}, usize{1}, kBlock - 3, kBlock, 2 * kBlock - 1})
        {
            for (const usize size : {usize{0}, usize{1}, usize{6}, kBlock, kBlock + 5})
            {
                if (offset + size <= bytes.size())
                {
                    CAPTURE(offset);
                    CAPTURE(size);
                    const auto part = package->read(*file, offset, size);
                    REQUIRE(part.has_value());
                    CHECK(std::ranges::equal(*part, std::span(bytes).subspan(offset, size)));
                }
            }
        }
    }
    // Compressed what gets smaller, as it is what does not.
    CHECK(package->readStored(*package->find("scenes/big/soft.bin"), "")->storedSize() < kBlock);
    CHECK(package->readStored(*package->find("scenes/big/hard.bin"), "")->storedSize() == 2 * kBlock);
}

TEST_CASE("io::PackageWriter: the files start where a page of the disk does, in the order they were added")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "test.kpak";
    const Files files = someFiles();
    REQUIRE(writePackage(path, files));
    const std::optional<Bytes> bytes = kay::readBinaryFile(path);
    REQUIRE(bytes.has_value());
    const auto header = recordAt<PackageHeader>(*bytes, 0);
    Bytes index(static_cast<usize>(header.indexSize));
    REQUIRE(kay::io::decompress(std::span(*bytes).subspan(static_cast<usize>(header.indexOffset)), index));
    const auto indexHeader = recordAt<kay::io::PackageIndexHeader>(index, 0);
    REQUIRE(indexHeader.fileCount == files.size());
    std::map<std::string, u64> offsets;
    for (u32 i = 0; i < indexHeader.fileCount; ++i)
    {
        const usize blocksAt =
            sizeof(kay::io::PackageIndexHeader) + indexHeader.fileCount * sizeof(kay::io::PackageFileRecord);
        const auto file = recordAt<kay::io::PackageFileRecord>(
            index, sizeof(kay::io::PackageIndexHeader) + i * sizeof(kay::io::PackageFileRecord));
        if (file.size == 0)
        {
            continue;
        }
        const auto block = recordAt<kay::io::PackageBlockRecord>(
            index, blocksAt + file.firstBlock * sizeof(kay::io::PackageBlockRecord));
        CHECK(block.offset % kay::io::kPackageAlignment == 0);
        const usize pathsAt = blocksAt + indexHeader.blockCount * sizeof(kay::io::PackageBlockRecord);
        const std::string name(reinterpret_cast<const char*>(index.data()) + pathsAt + file.pathOffset,
                               file.pathSize);
        offsets[name] = block.offset;
    }
    u64 before = 0;
    for (const auto& [name, content] : files)
    {
        if (!content.empty())
        {
            CAPTURE(name);
            CHECK(offsets.at(name) > before);
            before = offsets.at(name);
        }
    }

    // The same files give the same package.
    REQUIRE(writePackage(scratch.path() / "again.kpak", files));
    CHECK((kay::readBinaryFile(scratch.path() / "again.kpak") == bytes));
}

TEST_CASE("io::PackageWriter: a package that cannot be made leaves the one that was there")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "test.kpak";
    REQUIRE(writePackage(path, {{"a", textBytes("first")}}));
    const std::optional<Bytes> before = kay::readBinaryFile(path);
    const ExpectedErrors quiet;
    CHECK_FALSE(writePackage(path, {{"a", textBytes("1")}, {"b", {}}, {"a", textBytes("2")}}));
    for (const std::string_view bad : {"", "/a", "a/", "a//b", "./a", "a/..", "a\\b", "c:/a"})
    {
        CAPTURE(bad);
        CHECK_FALSE(writePackage(path, {{std::string(bad), textBytes("1")}}));
    }
    CHECK((kay::readBinaryFile(path) == before));
    CHECK_FALSE(std::filesystem::exists(scratch.path() / "test.kpak.tmp"));

    std::optional<kay::JobSystem> jobs = kay::JobSystem::create();
    REQUIRE(jobs.has_value());
    CHECK_FALSE(PackageWriter::create(scratch.path() / "missing" / "test.kpak", *jobs).has_value());
}

TEST_CASE("io::FileSystem: a package reads like the folder it was made of")
{
    const ScratchDirectory scratch;
    const Files files = someFiles();
    const std::filesystem::path folder = scratch.path() / "folder";
    for (const auto& [name, bytes] : files)
    {
        std::error_code error;
        std::filesystem::create_directories((folder / name).parent_path(), error);
        REQUIRE_FALSE(error);
        REQUIRE(kay::writeBinaryFile(folder / name, bytes));
    }
    REQUIRE(writePackage(scratch.path() / "test.kpak", files));
    FileSystem system;
    REQUIRE(system.mount("folder", folder));
    REQUIRE(system.mountPackage("package", scratch.path() / "test.kpak"));

    const auto both = [&system](const auto& ask)
    {
        return std::pair(ask("folder:/"), ask("package:/"));
    };
    for (const auto& [name, bytes] : files)
    {
        CAPTURE(name);
        const auto [whole, packed] =
            both([&](const std::string& mount) { return system.readFile(mount + name); });
        CHECK((whole == bytes));
        CHECK((packed == bytes));
        const auto [text, packedText] =
            both([&](const std::string& mount) { return system.readText(mount + name); });
        CHECK((text == packedText));
        const auto [stored, packedStored] =
            both([&](const std::string& mount) { return unpack(system.readStored(mount + name)); });
        CHECK((stored == bytes));
        CHECK((packedStored == bytes));
        const auto [start, packedStart] =
            both([&](const std::string& mount) { return unpack(system.readStored(mount + name, 5)); });
        REQUIRE(start.has_value());
        REQUIRE(packedStart.has_value());
        CHECK(start->size() == std::min<usize>(bytes.size(), 5));
        CHECK(packedStart->size() >= start->size());
        CHECK(std::ranges::equal(*start, std::span(*packedStart).first(start->size())));
        const auto [info, packedInfo] =
            both([&](const std::string& mount) { return system.info(mount + name); });
        REQUIRE(info.has_value());
        REQUIRE(packedInfo.has_value());
        CHECK(info->size == packedInfo->size);
        CHECK_FALSE(packedInfo->isDirectory);
        CHECK((packedInfo->modified == std::filesystem::last_write_time(scratch.path() / "test.kpak")));
        if (bytes.size() > 5)
        {
            const auto [part, packedPart] =
                both([&](const std::string& mount) { return system.readRange(mount + name, 2, 3); });
            REQUIRE(part.has_value());
            CHECK((part == packedPart));
        }
    }
    for (const std::string_view inside : {"", "scenes", "scenes/", "scenes/big", "./scenes/../scenes-2"})
    {
        CAPTURE(inside);
        const auto [entries, packed] =
            both([&](const std::string& mount) { return system.listDirectory(mount + std::string(inside)); });
        REQUIRE(entries.has_value());
        REQUIRE(packed.has_value());
        CHECK(std::ranges::equal(*entries, *packed, [](const DirectoryEntry& a, const DirectoryEntry& b)
                                 { return a.name == b.name && a.isDirectory == b.isDirectory; }));
        const std::optional<FileInfo> info = system.info("package:/" + std::string(inside));
        REQUIRE(info.has_value());
        CHECK(info->isDirectory);
    }
    CHECK_FALSE(system.info("package:/missing").has_value());
    CHECK_FALSE(system.info("package:/scenes/roo").has_value());

    const ExpectedErrors quiet;
    CHECK_FALSE(system.readFile("package:/missing").has_value());
    CHECK_FALSE(system.readFile("package:/scenes").has_value());
    CHECK_FALSE(system.readStored("package:/missing").has_value());
    CHECK_FALSE(system.readStored("folder:/missing").has_value());
    CHECK_FALSE(system.readStored("folder:/scenes").has_value());
    CHECK_FALSE(system.readText("package:/../a.txt").has_value());
    CHECK_FALSE(system.readRange("package:/a.txt", 8, 3).has_value());
    CHECK_FALSE(system.listDirectory("package:/a.txt").has_value());
    CHECK_FALSE(system.listDirectory("package:/missing").has_value());
    CHECK_FALSE(system.writeTextAtomic("package:/new", "text"));
    CHECK_FALSE(system.nativePath("package:/a.txt").has_value());
    CHECK_FALSE(system.mountPackage("other", scratch.path() / "missing.kpak"));
    CHECK_FALSE(system.mountPackage("other", folder));
}

TEST_CASE("io::Package: a damaged package is refused, or the file that is damaged")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "test.kpak";
    const Files files = {{"soft", softBytes(2 * kBlock)}, {"hard", hardBytes(kBlock)}, {"c", textBytes("c")}};
    REQUIRE(writePackage(path, files));
    const Bytes good = kay::readBinaryFile(path).value_or(Bytes());
    const auto header = recordAt<PackageHeader>(good, 0);
    const auto open = [&path](std::span<const std::byte> bytes)
    {
        REQUIRE(kay::writeBinaryFile(path, bytes));
        return Package::open(path);
    };
    REQUIRE(open(good).has_value());

    const ExpectedErrors quiet;
    for (const usize size : {usize{0}, usize{10}, sizeof(PackageHeader), good.size() / 2, good.size() - 1})
    {
        CAPTURE(size);
        CHECK_FALSE(open(std::span(good).first(size)).has_value());
    }
    Bytes longer = good;
    longer.push_back(std::byte{0});
    CHECK_FALSE(open(longer).has_value());

    const auto flipped = [&good](usize at)
    {
        Bytes bytes = good;
        bytes[at] ^= std::byte{0x10};
        return bytes;
    };
    for (usize at = 0; at < sizeof(PackageHeader); ++at) // every byte of the header
    {
        CAPTURE(at);
        CHECK_FALSE(open(flipped(at)).has_value());
    }
    for (auto at = static_cast<usize>(header.indexOffset); at < good.size(); ++at) // and of the index
    {
        CAPTURE(at);
        CHECK_FALSE(open(flipped(at)).has_value());
    }

    // A byte in the first block of "soft": that part of that file is lost, and nothing else.
    const std::optional<Package> package = open(flipped(kay::io::kPackageAlignment + 100));
    REQUIRE(package.has_value());
    const Package::File& soft = *package->find("soft");
    CHECK_FALSE(package->read(soft, 0, 1).has_value());
    CHECK_FALSE(package->read(soft, 0, 2 * kBlock).has_value());
    CHECK_FALSE(unpack(package->readStored(soft, "soft")).has_value());
    CHECK(package->read(soft, kBlock, kBlock).has_value());
    CHECK((package->read(*package->find("hard"), 0, kBlock) == files[1].second));
    // And one in a block that is stored as it is.
    const u64 hardAt = [&]
    {
        const auto found = std::ranges::search(good, std::span(files[1].second).first(64));
        return static_cast<u64>(found.begin() - good.begin());
    }();
    const std::optional<Package> other = open(flipped(static_cast<usize>(hardAt) + 5000));
    REQUIRE(other.has_value());
    CHECK_FALSE(other->read(*other->find("hard"), 0, kBlock).has_value());
    CHECK_FALSE(unpack(other->readStored(*other->find("hard"), "hard")).has_value());
    CHECK((other->read(*other->find("soft"), 0, 2 * kBlock) == files[0].second));
}

TEST_CASE("io::Package: an index that makes no sense, with the right hashes, never reads outside")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "test.kpak";
    REQUIRE(writePackage(path, {{"soft", softBytes(2 * kBlock)}, {"b/c", hardBytes(700)}, {"b/d", {}}}));
    const Bytes good = kay::readBinaryFile(path).value_or(Bytes());
    const auto header = recordAt<PackageHeader>(good, 0);
    const auto indexOffset = static_cast<usize>(header.indexOffset);
    Bytes index(static_cast<usize>(header.indexSize));
    REQUIRE(kay::io::decompress(std::span(good).subspan(indexOffset), index));

    // The package with another index, as a program with a mistake would write it.
    const auto openWith = [&](std::span<const std::byte> changed)
    {
        Bytes bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(indexOffset));
        bytes.insert(bytes.end(), changed.begin(), changed.end());
        PackageHeader wrong = header;
        wrong.indexStoredSize = changed.size();
        wrong.indexSize = changed.size();
        wrong.indexHash = kay::hash64(changed);
        wrong.fileSize = bytes.size();
        const auto headerBytes = std::as_bytes(std::span(&wrong, 1));
        wrong.headerHash = kay::hash64(headerBytes.first(offsetof(PackageHeader, headerHash)));
        std::ranges::copy(headerBytes, bytes.begin());
        REQUIRE(kay::writeBinaryFile(path, bytes));
        return Package::open(path);
    };
    const std::optional<Package> same = openWith(index); // the way of making it is right
    REQUIRE(same.has_value());
    CHECK(readEverything(*same) == 3);

    const ExpectedErrors quiet;
    CHECK_FALSE(openWith(std::span(index).first(index.size() - 1)).has_value());
    CHECK_FALSE(openWith(std::span(index).first(7)).has_value());
    usize refused = 0;
    constexpr std::array<std::byte, 4> kValues = {std::byte{0}, std::byte{1}, std::byte{0x7F},
                                                  std::byte{0xFF}};
    for (usize at = 0; at < index.size(); ++at)
    {
        for (const std::byte value : kValues)
        {
            Bytes changed = index;
            changed[at] = value;
            const std::optional<Package> package = openWith(changed);
            if (!package)
            {
                ++refused;
                continue;
            }
            readEverything(*package);
        }
    }
    CHECK(refused > index.size()); // most of the changes
}
