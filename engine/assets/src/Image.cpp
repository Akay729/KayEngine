// SPDX-License-Identifier: MIT
#include "kay/assets/Image.h"

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <cstring>
#include <utility>

#include "StbImage.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::assets
{
namespace
{

// The sRGB curves of IEC 61966-2-1, the same the GPU applies to *_SRGB textures.
[[nodiscard]] f32 srgbToLinear(f32 encoded)
{
    return encoded <= 0.04045f ? encoded / 12.92f : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
}

[[nodiscard]] f32 linearToSrgb(f32 linear)
{
    return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
}

// Linear value in [0, 1] of every sRGB-encoded byte, computed on first use and never changed after.
[[nodiscard]] const std::array<f32, 256>& srgbDecodeTable()
{
    static const std::array<f32, 256> table = []
    {
        std::array<f32, 256> values{};
        for (usize i = 0; i < values.size(); ++i)
        {
            values[i] = srgbToLinear(static_cast<f32>(i) / 255.0f);
        }
        return values;
    }();
    return table;
}

// [0, 1] -> byte, rounding to the nearest.
[[nodiscard]] std::byte unitToByte(f32 value)
{
    return static_cast<std::byte>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// Fills `destination` (destinationWidth x destinationHeight) with the box-filtered pixels of `source`. Each
// destination pixel averages the source pixels it covers: 2 per side, or 3 at the end of an odd side, or 1
// along a side that is already 1 pixel long.
void downsample(std::span<const std::byte> source, u32 sourceWidth, u32 sourceHeight,
                std::span<std::byte> destination, u32 destinationWidth, u32 destinationHeight,
                ColorSpace colorSpace)
{
    const std::array<f32, 256>& decodeSrgb = srgbDecodeTable();
    const bool srgb = colorSpace == ColorSpace::Srgb;
    for (u32 y = 0; y < destinationHeight; ++y)
    {
        const u32 firstRow = static_cast<u32>(u64{y} * sourceHeight / destinationHeight);
        const u32 endRow = static_cast<u32>(u64{y + 1} * sourceHeight / destinationHeight);
        for (u32 x = 0; x < destinationWidth; ++x)
        {
            const u32 firstColumn = static_cast<u32>(u64{x} * sourceWidth / destinationWidth);
            const u32 endColumn = static_cast<u32>(u64{x + 1} * sourceWidth / destinationWidth);
            std::array<f32, kImageBytesPerPixel> sum{};
            for (u32 row = firstRow; row < endRow; ++row)
            {
                for (u32 column = firstColumn; column < endColumn; ++column)
                {
                    const usize pixel = (usize{row} * sourceWidth + column) * kImageBytesPerPixel;
                    for (usize channel = 0; channel < kImageBytesPerPixel; ++channel)
                    {
                        const auto value = std::to_integer<u8>(source[pixel + channel]);
                        // Alpha (channel 3) is linear in every color space.
                        sum[channel] +=
                            srgb && channel < 3 ? decodeSrgb[value] : static_cast<f32>(value) / 255.0f;
                    }
                }
            }
            const auto covered = static_cast<f32>((endRow - firstRow) * (endColumn - firstColumn));
            const usize pixel = (usize{y} * destinationWidth + x) * kImageBytesPerPixel;
            for (usize channel = 0; channel < kImageBytesPerPixel; ++channel)
            {
                const f32 average = sum[channel] / covered;
                destination[pixel + channel] =
                    unitToByte(srgb && channel < 3 ? linearToSrgb(average) : average);
            }
        }
    }
}

// Keeps the levels from `first` on: they become levels 0, 1, ...
void dropLevelsBefore(Image& image, usize first)
{
    KAY_ASSERT(first < image.levels.size());
    const u64 removedBytes = image.levels[first].offset;
    image.pixels.erase(image.pixels.begin(),
                       image.pixels.begin() + static_cast<std::ptrdiff_t>(removedBytes));
    image.levels.erase(image.levels.begin(), image.levels.begin() + static_cast<std::ptrdiff_t>(first));
    for (ImageLevel& level : image.levels)
    {
        level.offset -= removedBytes;
    }
    image.width = image.levels.front().width;
    image.height = image.levels.front().height;
}

} // namespace

std::span<const std::byte> Image::levelPixels(u32 level) const
{
    KAY_ASSERT_MSG(level < levels.size(), "Image::levelPixels: level {} of {}", level, levels.size());
    const ImageLevel& selected = levels[level];
    return std::span(pixels).subspan(static_cast<usize>(selected.offset), static_cast<usize>(selected.size));
}

u32 mipLevelCount(u32 width, u32 height)
{
    KAY_ASSERT(width > 0 && height > 0);
    return static_cast<u32>(std::bit_width(std::max(width, height)));
}

void generateMips(Image& image)
{
    KAY_ASSERT(!image.levels.empty());
    const ImageLevel base = image.levels.front();
    const u32 count = mipLevelCount(base.width, base.height);

    std::vector<ImageLevel> levels(count);
    u64 totalBytes = 0;
    u32 width = base.width;
    u32 height = base.height;
    for (ImageLevel& level : levels)
    {
        level.width = width;
        level.height = height;
        level.offset = totalBytes;
        level.size = u64{width} * height * kImageBytesPerPixel;
        totalBytes += level.size;
        width = std::max(1u, width / 2);
        height = std::max(1u, height / 2);
    }

    std::vector<std::byte> pixels(static_cast<usize>(totalBytes));
    std::memcpy(pixels.data(), image.pixels.data() + base.offset, static_cast<usize>(base.size));
    const std::span<std::byte> all(pixels);
    for (usize i = 1; i < levels.size(); ++i)
    {
        const ImageLevel& above = levels[i - 1];
        const ImageLevel& level = levels[i];
        downsample(all.subspan(static_cast<usize>(above.offset), static_cast<usize>(above.size)), above.width,
                   above.height,
                   all.subspan(static_cast<usize>(level.offset), static_cast<usize>(level.size)), level.width,
                   level.height, image.colorSpace);
    }
    image.levels = std::move(levels);
    image.pixels = std::move(pixels);
}

Image imageFromPixels(u32 width, u32 height, std::vector<std::byte> pixels, std::string_view name,
                      const ImageLoadOptions& options)
{
    KAY_ASSERT(width > 0 && height > 0 && options.maxSize > 0);
    KAY_ASSERT_MSG(pixels.size() == u64{width} * height * kImageBytesPerPixel,
                   "imageFromPixels: {} bytes for a {}x{} image", pixels.size(), width, height);

    Image image;
    image.width = width;
    image.height = height;
    image.colorSpace = options.colorSpace;
    image.levels.push_back(ImageLevel{width, height, 0, pixels.size()});
    image.pixels = std::move(pixels);

    const bool tooLarge = width > options.maxSize || height > options.maxSize;
    if (options.generateMips || tooLarge)
    {
        generateMips(image);
    }
    if (tooLarge)
    {
        const auto fits = [&options](const ImageLevel& level)
        {
            return level.width <= options.maxSize && level.height <= options.maxSize;
        };
        const auto first = std::find_if(image.levels.begin(), image.levels.end(), fits);
        KAY_ASSERT(first != image.levels.end()); // the last level is 1x1
        dropLevelsBefore(image, static_cast<usize>(first - image.levels.begin()));
        logWarn("Image {} is {}x{}, more than {} pixels per side: its {}x{} level is used instead", name,
                width, height, options.maxSize, image.width, image.height);
    }
    if (!options.generateMips && image.levels.size() > 1)
    {
        image.levels.resize(1);
        image.pixels.resize(static_cast<usize>(image.levels.front().size));
    }
    return image;
}

std::optional<Image> decodeImage(std::span<const std::byte> encoded, std::string_view name,
                                 const ImageLoadOptions& options)
{
    if (encoded.size() > static_cast<usize>(INT_MAX))
    {
        logError("Cannot decode image {}: {} bytes is too large", name, encoded.size());
        return std::nullopt;
    }
    int width = 0;
    int height = 0;
    int channelsInFile = 0;
    stbi_uc* decoded = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(encoded.data()),
                                             static_cast<int>(encoded.size()), &width, &height,
                                             &channelsInFile, STBI_rgb_alpha);
    if (decoded == nullptr)
    {
        logError("Cannot decode image {}: {} (KayEngine reads PNG and JPEG)", name, stbi_failure_reason());
        return std::nullopt;
    }
    const usize size = static_cast<usize>(width) * static_cast<usize>(height) * kImageBytesPerPixel;
    std::vector<std::byte> pixels(size);
    std::memcpy(pixels.data(), decoded, size);
    stbi_image_free(decoded);
    return imageFromPixels(static_cast<u32>(width), static_cast<u32>(height), std::move(pixels), name,
                           options);
}

std::optional<Image> loadImage(const std::filesystem::path& path, const ImageLoadOptions& options)
{
    const std::optional<std::vector<std::byte>> encoded = readBinaryFile(path);
    if (!encoded)
    {
        return std::nullopt; // readBinaryFile has already logged why
    }
    return decodeImage(*encoded, toUtf8String(path), options);
}

} // namespace kay::assets
