// SPDX-License-Identifier: MIT
#pragma once

#include <string>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"

namespace kay::rhi
{

struct TextureTag;
// A 2D texture of a Device (see Device::createTexture). Its index() is also its index in the bindless arrays
// that shaders read (Device::textureIndex).
using TextureHandle = Handle<TextureTag>;

// Texture formats, named after Vulkan's without the VK_FORMAT_ prefix and the type suffixes.
enum class Format : u8
{
    Undefined,
    R8Unorm,      // R8_UNORM: one value from 0 to 1, such as the ambient occlusion
    Rg8Unorm,     // R8G8_UNORM: two values from 0 to 1, such as the edges that SMAA finds
    Rgba8Unorm,   // R8G8B8A8_UNORM: data, such as normal maps and roughness
    Rgba8Srgb,    // R8G8B8A8_SRGB: colors; shaders read them already converted to linear
    Bgra8Srgb,    // B8G8R8A8_SRGB: the swapchain
    Rgba16Float,  // R16G16B16A16_SFLOAT: HDR colors
    Rg11b10Float, // B10G11R11_UFLOAT: HDR colors without sign and alpha, in half the bytes; not every GPU can
                  // draw into it (Device::canDrawInto)
    Rg16Snorm,    // R16G16_SNORM: octahedral normals in the G-buffer
    Rg16Float,    // R16G16_SFLOAT: pairs of values, such as the ambient occlusion and its depth
    R16Float,     // R16_SFLOAT: one value, such as the ambient occlusion at half resolution
    R32Float,     // R32_SFLOAT: one precise value, such as a copy of the depth
    R32Uint,      // R32_UINT: a whole number, which shaders can change atomically in a storage texture
    D32Float,     // D32_SFLOAT: depth, with reversed Z
    // Compressed by who made the image, in blocks of 4 x 4 pixels that the GPU decompresses as it samples
    // them. Only for textures that shaders read: nothing can be drawn into them. Every desktop GPU has them.
    Bc4Unorm,   // BC4_UNORM, 8 bytes a block: one value from 0 to 1, in red
    Bc5Unorm,   // BC5_UNORM, 16 bytes: two values, in red and green, such as the x and y of a normal map
    Bc6hUfloat, // BC6H_UFLOAT, 16 bytes: linear colors without a sign, from 0 to 65504, such as a light
    Bc7Unorm,   // BC7_UNORM, 16 bytes: four values, such as roughness and metallic
    Bc7Srgb,    // BC7_SRGB, 16 bytes: colors, read already converted to linear, and alpha
};

// How a format stores its pixels: one by one, or in blocks of 4 x 4 for the compressed formats.
struct FormatBlock
{
    u32 size = 0; // pixels on a side: 1 or 4; 0 for Undefined
    u32 bytes = 0;
};
[[nodiscard]] FormatBlock formatBlock(Format format);
// Bytes of one pixel of `format`; 0 for Undefined and for the compressed formats, which have no such number.
[[nodiscard]] u32 formatBytesPerPixel(Format format);
// Bytes of an image, or of a mip level, of `width` x `height` pixels: whole blocks, also where the image ends
// in the middle of one.
[[nodiscard]] u64 formatImageBytes(Format format, u32 width, u32 height);
// True for the depth formats (D32Float).
[[nodiscard]] bool isDepthFormat(Format format);

// What a texture is used for; combine them with |. Ask only for what is needed: on some GPUs an extra usage
// costs speed, for example by turning off compression.
enum class TextureUsage : u8
{
    None = 0,
    Sampled = 1u << 0,         // read by shaders through a bindless array; loaded with uploadTexture
    ColorAttachment = 1u << 1, // drawn into as a color target
    DepthAttachment = 1u << 2, // drawn into as the depth target
    Storage = 1u << 3,         // read and written by compute shaders through the bindless array
    CopySource = 1u << 4,      // read back with readTexture
};

[[nodiscard]] constexpr TextureUsage operator|(TextureUsage a, TextureUsage b)
{
    return static_cast<TextureUsage>(static_cast<u8>(a) | static_cast<u8>(b));
}

// True when `usages` includes every usage in `wanted`.
[[nodiscard]] constexpr bool hasUsage(TextureUsage usages, TextureUsage wanted)
{
    return (static_cast<u8>(usages) & static_cast<u8>(wanted)) == static_cast<u8>(wanted);
}

struct TextureDesc
{
    u32 width = 0;
    u32 height = 0;
    // 1 to the full chain (assets::mipLevelCount); each level halves the one before, rounding down, never
    // below 1.
    u32 mipLevels = 1;
    Format format = Format::Rgba8Srgb;
    TextureUsage usage = TextureUsage::Sampled;
    std::string debugName; // shown by RenderDoc and in validation messages
    // Samples per pixel: 1, or 2, 4 or 8 for a multisampled target (MSAA), drawn with pipelines of as many
    // samples (GraphicsPipelineDesc::samples) and resolved into a texture of one sample
    // (CommandList::beginRendering). A multisampled texture has one mip level, is a color or depth
    // attachment, is not a storage texture, and can neither be uploaded nor read back; shaders read it, one
    // sample at a time, from its own bindless array (kBindlessMultisampledTexturesBinding). The counts a
    // format supports come from Device::supportedSampleCounts.
    u32 samples = 1;
    // A cubemap: six square faces, each of `width` x `height` pixels with its mip levels, that shaders read
    // by direction, from a bindless array of their own (kBindlessCubeTexturesBinding). Only Sampled. Each
    // level is uploaded with its faces one after the other, as one image six times as tall: +X, -X, +Y, -Y,
    // +Z and -Z, each turned as math::cubeDirection says.
    bool cube = false;
};

inline constexpr u32 kCubeFaces = 6;

} // namespace kay::rhi
