// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace kay
{
/// UTF-8 text of a path, for logging. On Windows path::string() would use the ANSI code page instead.
[[nodiscard]] std::string toUtf8String(const std::filesystem::path& path);

/// Reads a whole file. An empty file gives an empty vector; on failure logs an Error and returns nullopt.
[[nodiscard]] std::optional<std::vector<std::byte>> readBinaryFile(const std::filesystem::path& path);

/// Reads a whole file as text, byte for byte (no newline translation). On failure logs an Error and returns
/// nullopt.
[[nodiscard]] std::optional<std::string> readTextFile(const std::filesystem::path& path);

/// Writes `data` to a file, creating it or truncating it. On failure logs an Error and returns false.
[[nodiscard]] bool writeBinaryFile(const std::filesystem::path& path, std::span<const std::byte> data);

/// Like writeBinaryFile, but the file changes all at once or not at all: `data` goes to a temporary file
/// beside it (its name followed by ".tmp"), which then takes its place. A failure, or a crash or a power cut
/// halfway, leaves the previous file as it was. It waits for the disk: a few milliseconds on an SSD.
[[nodiscard]] bool replaceBinaryFile(const std::filesystem::path& path, std::span<const std::byte> data);
} // namespace kay
