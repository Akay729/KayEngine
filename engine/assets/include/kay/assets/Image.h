// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::assets
{

// Largest width or height of an image in v0.1, where textures are not compressed (ARCHITECTURE.md §5).
inline constexpr u32 kMaxImageSize = 1024;

// Bytes per pixel of every Image: 8-bit red, green, blue and alpha.
inline constexpr u32 kImageBytesPerPixel = 4;

// How the color channels are encoded. Alpha is always linear.
enum class ColorSpace : u8
{
    Srgb,   // colors (albedo, UI): sRGB-encoded, averaged in linear space when mipmaps are built
    Linear, // data (normal maps, roughness, masks): averaged as they are
};

// The sRGB curves of IEC 61966-2-1, the same the GPU applies to *_SRGB textures: from the encoded value of an
// image or of a color picker to the linear one of the materials and of the lights, and back.
[[nodiscard]] f32 srgbToLinear(f32 encoded);
[[nodiscard]] f32 linearToSrgb(f32 linear);

// One mipmap level of an Image.
struct ImageLevel
{
    u32 width = 0;
    u32 height = 0;
    u64 offset = 0; // first byte in Image::pixels
    u64 size = 0;   // width * height * kImageBytesPerPixel
};

// An RGBA8 image with its mipmaps: level 0 is the largest, and each level halves the previous one (rounding
// down, never below 1) down to the last. The levels are stored one after the other in `pixels`, rows from the
// top, without padding.
struct Image
{
    u32 width = 0; // of level 0
    u32 height = 0;
    ColorSpace colorSpace = ColorSpace::Srgb;
    std::vector<ImageLevel> levels;
    std::vector<std::byte> pixels;

    // The pixels of one level; `level` must be < levels.size().
    [[nodiscard]] std::span<const std::byte> levelPixels(u32 level) const;
};

struct ImageLoadOptions
{
    ColorSpace colorSpace = ColorSpace::Srgb;
    // Build every level down to 1x1; otherwise the image has only level 0.
    bool generateMips = true;
    // Images larger than this on either side lose their largest levels, with a warning, until they fit.
    u32 maxSize = kMaxImageSize;
};

// Reads and decodes a PNG or JPEG file (the image formats of glTF) into RGBA8, then applies `options`.
// Returns nullopt, after logging why, when the file is missing or is not a valid PNG or JPEG.
[[nodiscard]] std::optional<Image> loadImage(const std::filesystem::path& path,
                                             const ImageLoadOptions& options = {});

// Same as loadImage, from an encoded file already in memory. `name` only appears in the log messages.
[[nodiscard]] std::optional<Image> decodeImage(std::span<const std::byte> encoded, std::string_view name,
                                               const ImageLoadOptions& options = {});

// Builds an image from RGBA8 pixels, rows from the top, then applies `options`. `pixels` must hold exactly
// width * height * kImageBytesPerPixel bytes. `name` only appears in the log messages.
[[nodiscard]] Image imageFromPixels(u32 width, u32 height, std::vector<std::byte> pixels,
                                    std::string_view name, const ImageLoadOptions& options = {});

// Rebuilds every level after the first from level 0, with a box filter: each pixel is the average of the
// pixels it covers in the level above (2x2, or up to 3x3 where a side is odd). sRGB images are averaged in
// linear space.
void generateMips(Image& image);

// Number of levels of a full mipmap chain: 1 + log2 of the larger side, rounded down.
[[nodiscard]] u32 mipLevelCount(u32 width, u32 height);

} // namespace kay::assets
