// SPDX-License-Identifier: MIT
#include "kay/import/TextureBuilder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

#include "BlockCompressor.h"
#include "StbImageResize.h"
#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::import
{
namespace
{

using assets::ColorSpace;
using assets::Image;
using assets::PixelFormat;

constexpr std::array kTextureUses = {TextureUse::Color, TextureUse::ColorAndAlpha, TextureUse::Data,
                                     TextureUse::Normals, TextureUse::Mask};

[[nodiscard]] PixelFormat compressedFormat(TextureUse use)
{
    switch (use)
    {
        case TextureUse::Color:
        case TextureUse::ColorAndAlpha:
        case TextureUse::Data:
            return PixelFormat::Bc7;
        case TextureUse::Normals:
            return PixelFormat::Bc5;
        case TextureUse::Mask:
            return PixelFormat::Bc4;
    }
    return PixelFormat::Bc7;
}

// Fills `target` with `source`, RGBA8 both, made smaller. The colors are averaged in linear space, and where
// the alpha counts each one weighs as much as it is opaque. False when there is no memory for it.
[[nodiscard]] bool resize(std::span<const std::byte> source, u32 sourceWidth, u32 sourceHeight,
                          std::span<std::byte> target, u32 width, u32 height, TextureUse use)
{
    KAY_PROFILE_ZONE("Resize image");
    const bool normals = use == TextureUse::Normals;
    std::vector<f32> directions(normals ? target.size() : 0);
    void* const output = normals ? static_cast<void*>(directions.data()) : target.data();
    const stbir_datatype input =
        colorSpaceOf(use) == ColorSpace::Srgb ? STBIR_TYPE_UINT8_SRGB : STBIR_TYPE_UINT8;
    STBIR_RESIZE settings;
    stbir_resize_init(&settings, source.data(), static_cast<int>(sourceWidth), static_cast<int>(sourceHeight),
                      0, output, static_cast<int>(width), static_cast<int>(height), 0,
                      use == TextureUse::ColorAndAlpha ? STBIR_RGBA : STBIR_4CHANNEL, input);
    if (normals)
    {
        stbir_set_datatypes(&settings, input, STBIR_TYPE_FLOAT);
    }
    // The engine's samplers repeat the textures, so what is past a side is the other side.
    stbir_set_edgemodes(&settings, STBIR_EDGE_WRAP, STBIR_EDGE_WRAP);
    stbir_set_filters(&settings, STBIR_FILTER_MITCHELL, STBIR_FILTER_MITCHELL);
    if (stbir_resize_extended(&settings) == 0)
    {
        return false;
    }
    // The average of some directions is shorter than each of them: back to length 1.
    for (usize i = 0; i < directions.size(); i += 4)
    {
        std::array<f32, 3> normal{};
        f32 squared = 0.0f;
        for (usize axis = 0; axis < 3; ++axis)
        {
            normal[axis] = directions[i + axis] * 2.0f - 1.0f;
            squared += normal[axis] * normal[axis];
        }
        if (squared < 1e-3f)
        {
            // Opposite directions, of which only the rounding is left: as if the surface were flat.
            normal = {0.0f, 0.0f, 1.0f};
            squared = 1.0f;
        }
        const f32 scale = 0.5f / std::sqrt(squared);
        for (usize axis = 0; axis < 3; ++axis)
        {
            target[i + axis] = static_cast<std::byte>(
                std::lround(std::clamp(normal[axis] * scale + 0.5f, 0.0f, 1.0f) * 255.0f));
        }
        target[i + 3] = std::byte{255};
    }
    return true;
}

// How many texels have each alpha.
[[nodiscard]] std::array<usize, 256> countAlphas(std::span<const std::byte> pixels)
{
    std::array<usize, 256> counts{};
    for (usize i = 3; i < pixels.size(); i += 4)
    {
        ++counts[std::to_integer<usize>(pixels[i])];
    }
    return counts;
}

// The part of the texels, from 0 to 1, whose alpha is at least `cutoff`.
[[nodiscard]] f64 coverageOf(std::span<const std::byte> pixels, u32 cutoff)
{
    const std::array<usize, 256> counts = countAlphas(pixels);
    usize covered = 0;
    for (usize alpha = cutoff; alpha < counts.size(); ++alpha)
    {
        covered += counts[alpha];
    }
    return static_cast<f64>(covered) / (static_cast<f64>(pixels.size()) / 4.0);
}

// Multiplies the alphas of `pixels` so that `coverage` of the texels have at least `cutoff` (Castaño,
// "Computing Alpha Mipmaps", 2010).
void keepCoverage(std::span<std::byte> pixels, f64 coverage, u32 cutoff)
{
    const std::array<usize, 256> counts = countAlphas(pixels);
    const f64 wanted = coverage * static_cast<f64>(pixels.size()) / 4.0;
    // The alpha that must become the cutoff: the one with the right number of texels from it up, or 256 for
    // none of them. Among those as good, the nearest to the cutoff, which changes the alphas the least.
    u32 threshold = 256;
    f64 thresholdError = wanted;
    usize covered = 0;
    for (u32 alpha = 255; alpha > 0; --alpha)
    {
        covered += counts[alpha];
        const f64 error = std::abs(static_cast<f64>(covered) - wanted);
        const auto distance = [cutoff](u32 value)
        {
            return value > cutoff ? value - cutoff : cutoff - value;
        };
        if (error < thresholdError || (error == thresholdError && distance(alpha) < distance(threshold)))
        {
            threshold = alpha;
            thresholdError = error;
        }
    }
    for (usize i = 3; i < pixels.size(); i += 4)
    {
        const u32 alpha =
            std::to_integer<u32>(pixels[i]) * cutoff / threshold; // rounded down: below stays below
        pixels[i] = static_cast<std::byte>(std::min(alpha, 255u));
    }
}

} // namespace

std::string_view toString(TextureUse use)
{
    switch (use)
    {
        case TextureUse::Color:
            return "color";
        case TextureUse::ColorAndAlpha:
            return "colorAndAlpha";
        case TextureUse::Data:
            return "data";
        case TextureUse::Normals:
            return "normals";
        case TextureUse::Mask:
            return "mask";
    }
    return "unknown";
}

std::optional<TextureUse> textureUseFromText(std::string_view text)
{
    const auto found =
        std::ranges::find_if(kTextureUses, [text](TextureUse use) { return toString(use) == text; });
    return found != kTextureUses.end() ? std::optional(*found) : std::nullopt;
}

ColorSpace colorSpaceOf(TextureUse use)
{
    return use == TextureUse::Color || use == TextureUse::ColorAndAlpha ? ColorSpace::Srgb
                                                                        : ColorSpace::Linear;
}

std::optional<Image> buildTexture(Image source, const TextureOptions& options, std::string_view name,
                                  JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Build texture");
    KAY_ASSERT(source.format == PixelFormat::Rgba8 && !source.levels.empty());
    const std::span<std::byte> full = source.levelPixels(0);
    if (options.use == TextureUse::Color)
    {
        for (usize i = 3; i < full.size(); i += 4)
        {
            full[i] = std::byte{255};
        }
    }

    // Halved until it fits.
    const u32 limit = options.compress ? assets::kMaxCompressedImageSize : assets::kMaxImageSize;
    const u32 allLevels = assets::mipLevelCount(source.width, source.height);
    u32 skipped = 0;
    while (std::max(source.width, source.height) >> skipped > limit)
    {
        ++skipped;
    }
    Image texture;
    texture.width = std::max(1u, source.width >> skipped);
    texture.height = std::max(1u, source.height >> skipped);
    texture.colorSpace = colorSpaceOf(options.use);
    texture.levels = assets::imageLevels(texture.format, texture.width, texture.height,
                                         options.mipmaps ? allLevels - skipped : 1);
    texture.pixels.resize(static_cast<usize>(texture.levels.back().offset + texture.levels.back().size));
    if (skipped > 0)
    {
        logInfo("Image {} is {}x{}, more than {} pixels per side: it becomes {}x{}", name, source.width,
                source.height, limit, texture.width, texture.height);
    }

    // The smallest byte that passes the test of the shader, alpha >= cutoff.
    const bool masked = options.use == TextureUse::ColorAndAlpha && options.alphaCutoff > 0.0f;
    const u32 cutoff =
        static_cast<u32>(std::ceil(std::clamp(options.alphaCutoff, 1.0f / 255.0f, 1.0f) * 255.0f - 1e-3f));
    const f64 coverage = masked ? coverageOf(full, cutoff) : 0.0;
    std::atomic<bool> complete = true;
    const auto makeLevel = [&](u32 level)
    {
        const std::span<std::byte> pixels = texture.levelPixels(level);
        if (level + skipped == 0)
        {
            std::memcpy(pixels.data(), full.data(), full.size());
            return;
        }
        const assets::ImageLevel& size = texture.levels[level];
        if (!resize(full, source.width, source.height, pixels, size.width, size.height, options.use))
        {
            complete = false;
            return;
        }
        if (masked)
        {
            keepCoverage(pixels, coverage, cutoff);
        }
    };
    const auto levelCount = static_cast<u32>(texture.levels.size());
    if (jobs != nullptr)
    {
        jobs->parallelFor(levelCount, 1,
                          [&](u32 begin, u32 end, u32)
                          {
                              for (u32 level = begin; level < end; ++level)
                              {
                                  makeLevel(level);
                              }
                          });
    }
    else
    {
        for (u32 level = 0; level < levelCount; ++level)
        {
            makeLevel(level);
        }
    }
    if (!complete)
    {
        logError("Cannot make the mipmaps of {}: there is not enough memory", name);
        return std::nullopt;
    }
    if (!options.compress)
    {
        return texture;
    }

    source = {}; // its memory is not needed any more
    Image compressed;
    compressed.width = texture.width;
    compressed.height = texture.height;
    compressed.format = compressedFormat(options.use);
    compressed.colorSpace = texture.colorSpace;
    compressed.levels =
        assets::imageLevels(compressed.format, compressed.width, compressed.height, levelCount);
    compressed.pixels.resize(
        static_cast<usize>(compressed.levels.back().offset + compressed.levels.back().size));
    for (u32 level = 0; level < levelCount; ++level)
    {
        const assets::ImageLevel& size = texture.levels[level];
        compressBlocks(compressed.format, size.width, size.height, std::as_const(texture).levelPixels(level),
                       compressed.levelPixels(level), options.reduction, jobs);
    }
    return compressed;
}

} // namespace kay::import
