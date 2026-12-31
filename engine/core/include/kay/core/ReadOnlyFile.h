// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>

#include "kay/core/Types.h"

namespace kay
{

/// A file that stays open to be read in parts, such as a package. Any thread can read, several at once: each
/// call says where to read, and there is no position to share. On Linux a file that is replaced meanwhile
/// (replaceBinaryFile) goes on being read as it was.
class ReadOnlyFile
{
public:
    /// On failure logs an Error and returns nullopt.
    [[nodiscard]] static std::optional<ReadOnlyFile> open(const std::filesystem::path& path);
    ~ReadOnlyFile();
    ReadOnlyFile(ReadOnlyFile&& other) noexcept;
    ReadOnlyFile& operator=(ReadOnlyFile&& other) noexcept;
    ReadOnlyFile(const ReadOnlyFile&) = delete;
    ReadOnlyFile& operator=(const ReadOnlyFile&) = delete;

    /// In bytes, when it was opened.
    [[nodiscard]] u64 size() const { return m_size; }
    [[nodiscard]] const std::filesystem::path& path() const { return m_path; }

    /// Fills `bytes` with those that start at `offset`. False, after logging an Error, when they are not all
    /// there or the disk fails: `bytes` then holds nothing useful.
    [[nodiscard]] bool read(u64 offset, std::span<std::byte> bytes) const;

private:
    ReadOnlyFile(std::filesystem::path path, int descriptor, u64 size);

    std::filesystem::path m_path;
    int m_descriptor = -1; // -1 on the systems without pread, where each read opens the file
    u64 m_size = 0;
};

} // namespace kay
