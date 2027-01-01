// SPDX-License-Identifier: MIT
#pragma once

// From the picture that somebody drew to the texture that the GPU reads: mipmaps made with care, and the
// compression into the BC formats. It takes seconds, so it is work for the cooker.

#include <optional>
#include <string_view>

#include "kay/assets/Image.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::import
{

// What the shaders read in a texture. It decides how its mipmaps are averaged and which format it gets.
enum class TextureUse : u8
{
    Color,         // colors, sRGB; nobody reads the alpha, which becomes 1. BC7
    ColorAndAlpha, // colors, sRGB, and how opaque they are: they count for as much as they are seen. BC7
    Data,          // up to four unrelated numbers, such as roughness and metallic. BC7
    Normals,       // a normal map in tangent space: x and y, from which the shader computes z. BC5
    Mask,          // one number, in red, such as the ambient occlusion. BC4
};

// "color", "colorAndAlpha", "data", "normals", "mask": the names in the .meta files.
[[nodiscard]] std::string_view toString(TextureUse use);
[[nodiscard]] std::optional<TextureUse> textureUseFromText(std::string_view text);
[[nodiscard]] assets::ColorSpace colorSpaceOf(TextureUse use);

// The largest value of TextureOptions::reduction.
inline constexpr f32 kMaxTextureReduction = 10.0f;

struct TextureOptions
{
    TextureUse use = TextureUse::ColorAndAlpha;
    // With ColorAndAlpha, for a material that cuts what has less alpha than this (AlphaMode::Mask): every
    // level keeps as much of the surface as the first, while a plain average makes leaves and fences vanish
    // in the distance. 0: the alpha is averaged and nothing else.
    f32 alphaCutoff = 0.0f;
    // Off: the first level alone, for what nobody sees from far away in one piece, such as a lightmap, where
    // the pixels beside each other can belong to things that are not.
    bool mipmaps = true;
    // Off: RGBA8, four times the memory (eight for a Mask), to compare the two.
    bool compress = true;
    // Rate-distortion optimization: above 0, blocks that look alike become the same, and zstd makes smaller
    // files of them. The video memory stays the same, and the quality goes down: with 0.25 about 8% less on
    // the disk for 0.8 dB, with 1 21% for 5 dB, and it takes 15 times as long.
    f32 reduction = 0.0f;
};

// Builds the texture of `source`, an RGBA8 image of which only level 0 counts: every level down to 1x1, each
// filtered from the full image, which repeats at its sides as the sampler repeats it. An image larger than
// the limit (assets::kMaxCompressedImageSize, or kMaxImageSize without compression) is halved until it fits.
// The result does not depend on `jobs`, which shares the work among its threads. nullopt, after logging why
// with `name`, only when there is no memory for the filters.
[[nodiscard]] std::optional<assets::Image> buildTexture(assets::Image source, const TextureOptions& options,
                                                        std::string_view name, JobSystem* jobs = nullptr);

} // namespace kay::import
