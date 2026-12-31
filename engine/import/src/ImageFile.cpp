// SPDX-License-Identifier: MIT
#include "kay/import/ImageFile.h"

#include <climits>
#include <cstring>
#include <utility>
#include <vector>

#include "StbImage.h"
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

} // namespace kay::import
