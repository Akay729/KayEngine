// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::assets
{

// Largest width or height of an image (ARCHITECTURE.md §5): of one that is not compressed, and of one that
// is. At its limit a compressed image takes as much video memory as the other: a quarter for each pixel.
inline constexpr u32 kMaxImageSize = 1024;
inline constexpr u32 kMaxCompressedImageSize = 2048;

// Bytes per pixel of the images that are not compressed: 8-bit red, green, blue and alpha.
inline constexpr u32 kImageBytesPerPixel = 4;

// How the pixels of an Image are stored.
enum class PixelFormat : u8
{
    Rgba8, // kImageBytesPerPixel bytes for each pixel
    // Blocks of 4 x 4 pixels, which only the tools make (kay::import::buildTexture) and only the GPU reads:
    Bc4,  // 8 bytes a block: one value, in red
    Bc5,  // 16 bytes: two values, in red and green, such as the x and y of a normal map
    Bc6h, // 16 bytes: a linear color from 0 to 65504, such as a light; the lightmaps (kay::bake)
    Bc7,  // 16 bytes: red, green, blue and alpha
};

// "RGBA8", "BC4", "BC5", "BC6H", "BC7".
[[nodiscard]] std::string_view toString(PixelFormat format);
// The bytes of `width` x `height` pixels: whole blocks, also where the image ends in the middle of one.
[[nodiscard]] u64 pixelBytes(PixelFormat format, u32 width, u32 height);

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
    u64 size = 0;   // pixelBytes of the image's format
};

// The first `count` levels of an image whose level 0 is `width` x `height`, one after the other in its
// pixels.
[[nodiscard]] std::vector<ImageLevel> imageLevels(PixelFormat format, u32 width, u32 height, u32 count);

// An image with its mipmaps: level 0 is the largest, and each level halves the previous one (rounding
// down, never below 1) down to the last. The levels are stored one after the other in `pixels`, rows from the
// top (of blocks, in the compressed formats), without padding.
struct Image
{
    u32 width = 0; // of level 0
    u32 height = 0;
    PixelFormat format = PixelFormat::Rgba8;
    ColorSpace colorSpace = ColorSpace::Srgb;
    std::vector<ImageLevel> levels;
    std::vector<std::byte> pixels;

    // The pixels of one level; `level` must be < levels.size().
    [[nodiscard]] std::span<const std::byte> levelPixels(u32 level) const;
    [[nodiscard]] std::span<std::byte> levelPixels(u32 level);
};

struct ImageLoadOptions
{
    ColorSpace colorSpace = ColorSpace::Srgb;
    // Build every level down to 1x1; otherwise the image has only level 0.
    bool generateMips = true;
    // Images larger than this on either side lose their largest levels, with a warning, until they fit.
    u32 maxSize = kMaxImageSize;
};

// Builds an image from RGBA8 pixels, rows from the top, then applies `options`. `pixels` must hold exactly
// width * height * kImageBytesPerPixel bytes. `name` only appears in the log messages.
[[nodiscard]] Image imageFromPixels(u32 width, u32 height, std::vector<std::byte> pixels,
                                    std::string_view name, const ImageLoadOptions& options = {});

// Leaves out the levels of `image` larger than `maxSize` pixels on either side, but for the last one. In
// every format.
void limitSize(Image& image, u32 maxSize);

// Rebuilds every level after the first of an RGBA8 image from level 0, with a box filter: each pixel is the
// average of the pixels it covers in the level above (2x2, or up to 3x3 where a side is odd). sRGB images are
// averaged in linear space. Fast, for the images read from their sources; the cooker has better filters
// (kay::import::buildTexture).
void generateMips(Image& image);

// Number of levels of a full mipmap chain: 1 + log2 of the larger side, rounded down.
[[nodiscard]] u32 mipLevelCount(u32 width, u32 height);

} // namespace kay::assets
