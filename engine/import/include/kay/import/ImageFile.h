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

} // namespace kay::import
