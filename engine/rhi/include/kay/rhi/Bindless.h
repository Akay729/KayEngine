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

// Most textures the bindless arrays can hold; a device with lower limits holds fewer.
inline constexpr u32 kMaxBindlessTextures = 16384;
inline constexpr u32 kMaxBindlessStorageTextures = 4096;

// Indices of the fixed samplers in the sampler array. Every one filters mipmaps; only kSamplerLinearRepeat is
// anisotropic.
inline constexpr u32 kSamplerLinearRepeat = 0;  // surfaces: trilinear, anisotropic, repeated
inline constexpr u32 kSamplerLinearClamp = 1;   // full-screen passes: trilinear, clamped to the edge
inline constexpr u32 kSamplerNearestRepeat = 2; // pixel art, lookup tables
inline constexpr u32 kSamplerNearestClamp = 3;  // reading one texel of a render target
inline constexpr u32 kSamplerCount = 4;

// Anisotropy of kSamplerLinearRepeat, lowered to the GPU's limit. It becomes a quality setting in M3.
inline constexpr u32 kSamplerAnisotropy = 8;

// Size of the push constant block of the single pipeline layout: the minimum Vulkan guarantees.
inline constexpr u32 kPushConstantSize = 128;

} // namespace kay::rhi
