// SPDX-License-Identifier: MIT
#include "kay/import/ImageFile.h"

#include <climits>
#include <cstring>
#include <utility>
#include <vector>

#include "StbImage.h"
#include "kay/assets/Ktx2.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"

namespace kay::import
{

std::optional<assets::Image> decodeImage(std::span<const std::byte> encoded, std::string_view name,
                                         const assets::ImageLoadOptions& options)
{
    KAY_PROFILE_ZONE("Decode image");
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
    const usize size = static_cast<usize>(width) * static_cast<usize>(height) * assets::kImageBytesPerPixel;
    std::vector<std::byte> pixels(size);
    std::memcpy(pixels.data(), decoded, size);
    stbi_image_free(decoded);
    return assets::imageFromPixels(static_cast<u32>(width), static_cast<u32>(height), std::move(pixels), name,
                                   options);
}

std::optional<assets::Image> loadImage(const std::filesystem::path& path,
                                       const assets::ImageLoadOptions& options)
{
    const std::optional<std::vector<std::byte>> encoded = readBinaryFile(path);
    if (!encoded)
    {
        return std::nullopt; // readBinaryFile has already logged why
    }
    return decodeImage(*encoded, toUtf8String(path), options);
}

bool hasTransparency(std::span<const std::byte> encoded, std::string_view name)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    if (encoded.size() > static_cast<usize>(INT_MAX) ||
        stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(encoded.data()),
                              static_cast<int>(encoded.size()), &width, &height, &channels) == 0)
    {
        return false; // whoever loads it says why
    }
    // A PNG without an alpha channel can still name a transparent color, in a chunk before its pixels.
    const std::string_view file(reinterpret_cast<const char*>(encoded.data()), encoded.size());
    const bool hasAlphaChannel = channels == STBI_grey_alpha || channels == STBI_rgb_alpha;
    if (!hasAlphaChannel && file.substr(0, file.find("IDAT")).find("tRNS") == std::string_view::npos)
    {
        return false;
    }
    assets::ImageLoadOptions options;
    options.generateMips = false;
    options.maxSize = assets::kAnyImageSize;
    const std::optional<assets::Image> image = decodeImage(encoded, name, options);
    if (!image)
    {
        return false;
    }
    for (usize alpha = 3; alpha < image->pixels.size(); alpha += assets::kImageBytesPerPixel)
    {
        if (image->pixels[alpha] != std::byte{0xFF})
        {
            return true;
        }
    }
    return false;
}

} // namespace kay::import
