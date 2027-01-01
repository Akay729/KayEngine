// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// How much of the light that comes evenly from all around the specular lobe of shaders/common/brdf.slang
// reflects, for each angle of view and each roughness: the DFG term of the split sum (Karis, "Real Shading in
// Unreal Engine 4", 2013), computed ahead by engine/render/src/make_dfg_table.py.

// The entries on each side of the table. The square root of the cosine between the normal and the view goes
// from 0 to 1 along its columns, the perceptual roughness along its rows.
inline constexpr u32 kDfgTableSide = 32;

// The two numbers A and B for these, between the entries around them as the shaders read them: a surface
// whose reflectance at normal incidence is f0 reflects f0 * A + B.
[[nodiscard]] math::Vec2 dfgAt(f32 nDotV, f32 perceptualRoughness);

// The table as a texture, whose copy reaches the GPU as that of Device::uploadTexture. Invalid, after logging
// why, when it cannot be created.
[[nodiscard]] rhi::TextureHandle createDfgTexture(rhi::Device& device);

} // namespace kay::render
