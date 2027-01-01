// SPDX-License-Identifier: MIT
#include "kay/assets/Ktx2.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/Compression.h"

namespace kay::assets
{
namespace
{

struct NamedFormat
{
    u32 vkFormat = 0;
    PixelFormat format = PixelFormat::Rgba8;
    ColorSpace colorSpace = ColorSpace::Srgb;
};

// Numbers of VkFormat, which the KTX2 files use: this module does not know Vulkan.
constexpr std::array kFormats = {
    NamedFormat{37, PixelFormat::Rgba8, ColorSpace::Linear}, // VK_FORMAT_R8G8B8A8_UNORM
    NamedFormat{43, PixelFormat::Rgba8, ColorSpace::Srgb},   // VK_FORMAT_R8G8B8A8_SRGB
    NamedFormat{139, PixelFormat::Bc4, ColorSpace::Linear},  // VK_FORMAT_BC4_UNORM_BLOCK
    NamedFormat{141, PixelFormat::Bc5, ColorSpace::Linear},  // VK_FORMAT_BC5_UNORM_BLOCK
    NamedFormat{143, PixelFormat::Bc6h, ColorSpace::Linear}, // VK_FORMAT_BC6H_UFLOAT_BLOCK
    NamedFormat{145, PixelFormat::Bc7, ColorSpace::Linear},  // VK_FORMAT_BC7_UNORM_BLOCK
    NamedFormat{146, PixelFormat::Bc7, ColorSpace::Srgb},    // VK_FORMAT_BC7_SRGB_BLOCK
};

// The largest side of an image: what every GPU of a desktop takes.
constexpr u32 kMaxKtx2Size = 16384;

// Whether `size` bytes from `offset` are inside a list of `total`.
[[nodiscard]] bool isInside(u64 offset, u64 size, u64 total)
{
    return offset <= total && size <= total - offset;
}

// The header, when `file` starts with that of a KTX2.
[[nodiscard]] std::optional<Ktx2Header> readHeader(std::span<const std::byte> file)
{
    Ktx2Header header;
    if (file.size() < sizeof(header))
    {
        return std::nullopt;
    }
    std::memcpy(&header, file.data(), sizeof(header));
    if (header.identifier != kKtx2Identifier)
    {
        return std::nullopt;
    }
    return header;
}

// The value of `key` in the key/value data, inside `file`. Empty when it is not there.
[[nodiscard]] std::span<const std::byte> findValue(std::span<const std::byte> file, const Ktx2Header& header,
                                                   std::string_view key)
{
    if (!isInside(header.kvdByteOffset, header.kvdByteLength, file.size()))
    {
        return {};
    }
    std::span<const std::byte> rest = file.subspan(header.kvdByteOffset, header.kvdByteLength);
    // Each entry: its length, the key, a zero, the value, and up to 3 bytes to the next multiple of 4.
    u32 length = 0;
    while (rest.size() > sizeof(length))
    {
        std::memcpy(&length, rest.data(), sizeof(length));
        rest = rest.subspan(sizeof(length));
        if (length > rest.size())
        {
            return {};
        }
        const std::span<const std::byte> entry = rest.first(length);
        if (entry.size() > key.size() && std::memcmp(entry.data(), key.data(), key.size()) == 0 &&
            entry[key.size()] == std::byte{0})
        {
            return entry.subspan(key.size() + 1);
        }
        rest = rest.subspan(std::min(rest.size(), (usize{length} + 3) / 4 * 4));
    }
    return {};
}

[[nodiscard]] std::optional<Hash128> readHash(std::span<const std::byte> digits)
{
    return hash128FromText(std::string_view(reinterpret_cast<const char*>(digits.data()), digits.size()));
}

} // namespace

u32 ktx2Format(PixelFormat format, ColorSpace colorSpace)
{
    const auto found =
        std::ranges::find_if(kFormats, [&](const NamedFormat& named)
                             { return named.format == format && named.colorSpace == colorSpace; });
    KAY_ASSERT_MSG(found != kFormats.end(), "ktx2Format: {} has no sRGB format", toString(format));
    return found->vkFormat;
}

Hash128 ktx2ContentHash(std::span<const std::byte> file, std::span<const std::byte> hash)
{
    const auto before = static_cast<usize>(hash.data() - file.data());
    KAY_ASSERT(before <= file.size() && hash.size() <= file.size() - before);
    Hasher hasher;
    hasher.addBytes(file.first(before));
    hasher.addBytes(file.subspan(before + hash.size()));
    return hasher.finish();
}

std::optional<Image> readKtx2(std::span<const std::byte> file, std::string_view name, u32 maxSize)
{
    KAY_PROFILE_ZONE("Read KTX2");
    const auto refuse = [name](std::string_view why) -> std::optional<Image>
    {
        logError("Cannot read {}: {}. kay-cook --force makes it again", name, why);
        return std::nullopt;
    };
    const std::optional<Ktx2Header> header = readHeader(file);
    if (!header)
    {
        return refuse("it is not a KTX2 file");
    }
    const std::span<const std::byte> hashDigits = findValue(file, *header, kKtx2HashKey);
    const std::optional<Hash128> hash = readHash(hashDigits);
    if (!hash)
    {
        return refuse("it was not made by kay-cook, or it is damaged");
    }
    if (ktx2ContentHash(file, hashDigits) != *hash)
    {
        return refuse("its content is damaged");
    }
    // From here on something wrong means a file made by other means: the hash says that this is how it was
    // written.
    const auto format = std::ranges::find(kFormats, header->vkFormat, &NamedFormat::vkFormat);
    if (format == kFormats.end() || header->pixelDepth != 0 || header->layerCount != 0 ||
        header->faceCount != 1 || header->supercompressionScheme != kKtx2Zstandard)
    {
        return refuse("it is not a 2D texture in a format that the engine reads");
    }
    const u32 width = header->pixelWidth;
    const u32 height = header->pixelHeight;
    if (width == 0 || height == 0 || width > kMaxKtx2Size || height > kMaxKtx2Size ||
        header->levelCount == 0 || header->levelCount > mipLevelCount(width, height) ||
        !isInside(sizeof(Ktx2Header), header->levelCount * sizeof(Ktx2Level), file.size()))
    {
        return refuse("its size or its levels make no sense");
    }
    std::vector<Ktx2Level> records(header->levelCount);
    std::memcpy(records.data(), file.data() + sizeof(Ktx2Header), records.size() * sizeof(Ktx2Level));

    // The levels that fit in maxSize, and the last one in any case.
    u32 first = 0;
    while (first + 1 < header->levelCount && std::max(width >> first, height >> first) > maxSize)
    {
        ++first;
    }
    Image image;
    image.width = std::max(1u, width >> first);
    image.height = std::max(1u, height >> first);
    image.format = format->format;
    image.colorSpace = format->colorSpace;
    image.levels = imageLevels(image.format, image.width, image.height, header->levelCount - first);
    // All of them before asking for the memory, which a false size could make enormous.
    for (u32 level = 0; level < image.levels.size(); ++level)
    {
        const Ktx2Level& record = records[first + level];
        if (!isInside(record.byteOffset, record.byteLength, file.size()) ||
            record.uncompressedByteLength != image.levels[level].size)
        {
            return refuse("one of its levels is outside the file, or has another size");
        }
    }
    image.pixels.resize(static_cast<usize>(image.levels.back().offset + image.levels.back().size));
    for (u32 level = 0; level < image.levels.size(); ++level)
    {
        const Ktx2Level& record = records[first + level];
        if (!io::decompress(
                file.subspan(static_cast<usize>(record.byteOffset), static_cast<usize>(record.byteLength)),
                image.levelPixels(level)))
        {
            return refuse("one of its levels cannot be decompressed");
        }
    }
    return image;
}

std::optional<Hash128> ktx2Key(std::span<const std::byte> start)
{
    const std::optional<Ktx2Header> header = readHeader(start);
    return header ? readHash(findValue(start, *header, kKtx2SourceKey)) : std::nullopt;
}

} // namespace kay::assets
