// SPDX-License-Identifier: MIT
// The global descriptor set as shaders see it. shaders/common/bindless.slang mirrors these values: change
// both together.
#pragma once

#include "kay/core/Types.h"

namespace kay::rhi
{

// Bindings of set 0, the only descriptor set of the engine (ARCHITECTURE.md §4).
inline constexpr u32 kBindlessTexturesBinding = 0;        // sampled textures, indexed by Device::textureIndex
inline constexpr u32 kBindlessSamplersBinding = 1;        // the fixed samplers below
inline constexpr u32 kBindlessStorageTexturesBinding = 2; // storage textures, indexed by Device::textureIndex
inline constexpr u32 kBindlessComparisonSamplersBinding = 3; // the fixed comparison samplers below
// Sampled textures with more than one sample (TextureDesc::samples), indexed by Device::textureIndex: shaders
// declare them with another type (Texture2DMS), which cannot share binding 0.
inline constexpr u32 kBindlessMultisampledTexturesBinding = 4;
// Cubemaps (TextureDesc::cube), indexed by Device::textureIndex: TextureCube in the shaders.
inline constexpr u32 kBindlessCubeTexturesBinding = 5;

// Most textures the bindless arrays can hold; a device with lower limits holds fewer.
inline constexpr u32 kMaxBindlessTextures = 16384;
inline constexpr u32 kMaxBindlessStorageTextures = 4096;

// Indices of the fixed samplers in the sampler array. Every one filters mipmaps; only kSamplerLinearRepeat is
// anisotropic, as much as DeviceDesc::anisotropy and Device::setAnisotropy say.
inline constexpr u32 kSamplerLinearRepeat = 0;  // surfaces: trilinear, anisotropic, repeated
inline constexpr u32 kSamplerLinearClamp = 1;   // full-screen passes: trilinear, clamped to the edge
inline constexpr u32 kSamplerNearestRepeat = 2; // pixel art, lookup tables
inline constexpr u32 kSamplerNearestClamp = 3;  // reading one texel of a render target
inline constexpr u32 kSamplerCount = 4;

// Indices of the fixed comparison samplers, a binding of their own because shaders declare them with another
// type (SamplerComparisonState). Sampling a depth texture with one compares a depth with the texels instead
// of reading them, and returns the fraction of the texels that pass. kComparisonSamplerShadow: shadow maps.
// Bilinear, so one sample weighs 2 x 2 texels; passes where the depth is greater than or equal to the
// texel's, nearer with reversed Z; outside the texture the texels are at the far plane (0), so every depth
// passes there. One mip level.
inline constexpr u32 kComparisonSamplerShadow = 0;
inline constexpr u32 kComparisonSamplerCount = 1;

// Size of the push constant block of the single pipeline layout: the minimum Vulkan guarantees.
inline constexpr u32 kPushConstantSize = 128;

} // namespace kay::rhi
