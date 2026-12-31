// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/io/Compression.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{

// Makes a package (Package.h). For the tools: a game only reads.
//
//     std::optional<PackageWriter> package = PackageWriter::create("content.kpak", jobs);
//     bool good = package && package->add("scenes/room.glb", room) && package->add("a.txt", text) &&
//                 package->finish();
//
// The files are read faster in the order in which they are added. The package is written beside its place, in
// a file with ".tmp" in the end of its name, and takes it with finish(): until then, or when something goes
// wrong, the one that was there stays as it was. The same files in the same order give the same bytes.
class PackageWriter
{
public:
    // `level` is that of compress. False results are all logged.
    [[nodiscard]] static std::optional<PackageWriter>
    create(const std::filesystem::path& path, JobSystem& jobs, i32 level = kMaxCompressionLevel);
    // Without a finish() before, what was written is removed.
    ~PackageWriter();
    PackageWriter(PackageWriter&& other) noexcept;
    PackageWriter& operator=(PackageWriter&& other) noexcept;
    PackageWriter(const PackageWriter&) = delete;
    PackageWriter& operator=(const PackageWriter&) = delete;

    // `path` is the one in the package, such as "scenes/room.glb": folders separated by "/", without "." and
    // "..". The threads of the job system compress the bytes, which are on the disk when it returns.
    [[nodiscard]] bool add(std::string_view path, std::span<const std::byte> bytes);
    // Writes the index and puts the package in its place. Nothing can be added after. False also when two
    // files have the same path.
    [[nodiscard]] bool finish();

private:
    struct State;
    explicit PackageWriter(std::unique_ptr<State> state);
    std::unique_ptr<State> m_state;
};

} // namespace kay::io
