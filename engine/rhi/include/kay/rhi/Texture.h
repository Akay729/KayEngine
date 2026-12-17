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
    R8Unorm,     // R8_UNORM: one value from 0 to 1, such as the ambient occlusion
    Rgba8Unorm,  // R8G8B8A8_UNORM: data, such as normal maps and roughness
    Rgba8Srgb,   // R8G8B8A8_SRGB: colors; shaders read them already converted to linear
    Bgra8Srgb,   // B8G8R8A8_SRGB: the swapchain
    Rgba16Float, // R16G16B16A16_SFLOAT: HDR colors
    Rg16Snorm,   // R16G16_SNORM: octahedral normals in the G-buffer
    Rg16Float,   // R16G16_SFLOAT: pairs of values, such as the ambient occlusion and its depth
    R16Float,    // R16_SFLOAT: one value, such as the ambient occlusion at half resolution
    R32Float,    // R32_SFLOAT: one precise value, such as a copy of the depth
    D32Float,    // D32_SFLOAT: depth, with reversed Z
};

// Bytes of one pixel of `format`; 0 for Undefined.
[[nodiscard]] u32 formatBytesPerPixel(Format format);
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
};

} // namespace kay::rhi
