// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/assets/Image.h"

namespace kay::import
{

// Reads and decodes a PNG or JPEG file (the image formats of glTF) into RGBA8, then applies `options`.
// Returns nullopt, after logging why, when the file is missing or is not a valid PNG or JPEG.
[[nodiscard]] std::optional<assets::Image> loadImage(const std::filesystem::path& path,
                                                     const assets::ImageLoadOptions& options = {});

// Same as loadImage, from an encoded file already in memory. `name` only appears in the log messages.
[[nodiscard]] std::optional<assets::Image> decodeImage(std::span<const std::byte> encoded,
                                                       std::string_view name,
                                                       const assets::ImageLoadOptions& options = {});

// Whether some pixel of a PNG or JPEG file, already in memory, has an alpha below 1. It decodes the file only
// when its header says that there can be one. False, logged like decodeImage, when the pixels cannot be
// decoded.
[[nodiscard]] bool hasTransparency(std::span<const std::byte> encoded, std::string_view name);

} // namespace kay::import
