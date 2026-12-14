// SPDX-License-Identifier: MIT
// Private to render: the C++ mirrors of what shaders/gbuffer.slang, shaders/gbuffer_view.slang and
// shaders/common/gbuffer.slang read from buffers and push constants, in the scalar layout. Change both sides
// together: the asserts below catch a size or an offset that moved on this side only.
#pragma once

#include <array>
#include <cstddef>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::render
{

// common/gbuffer.slang: a material slot without a texture, and the bits of GpuMaterial::flags.
inline constexpr u32 kNoTexture = 0xFFFF'FFFFu;
inline constexpr u32 kMaterialAlphaMask = 1;
inline constexpr u32 kMaterialDoubleSided = 2;

// gbuffer.slang: the bit of GBufferPushConstants::flags for an instance whose transform mirrors its mesh.
inline constexpr u32 kInstanceMirrored = 1;

// Material in common/gbuffer.slang: 72 bytes.
struct GpuMaterial
{
    std::array<f32, 4> baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f}; // linear RGBA
    std::array<f32, 3> emissive = {0.0f, 0.0f, 0.0f};              // emissiveFactor * emissiveStrength
    f32 metallicFactor = 1.0f;
    f32 roughnessFactor = 1.0f;
    f32 normalScale = 1.0f;
    f32 occlusionStrength = 1.0f;
    f32 alphaCutoff = 0.5f;
    u32 baseColorTexture = kNoTexture; // Device::textureIndex
    u32 metallicRoughnessTexture = kNoTexture;
    u32 normalTexture = kNoTexture;
    u32 occlusionTexture = kNoTexture;
    u32 emissiveTexture = kNoTexture;
    u32 flags = 0; // kMaterial*
};
static_assert(sizeof(GpuMaterial) == 72, "must match Material in shaders/common/gbuffer.slang");
static_assert(offsetof(GpuMaterial, emissive) == 16 && offsetof(GpuMaterial, alphaCutoff) == 44 &&
                  offsetof(GpuMaterial, baseColorTexture) == 48 && offsetof(GpuMaterial, flags) == 68,
              "must match Material in shaders/common/gbuffer.slang");

// Instance in gbuffer.slang: 100 bytes, the frame's data of one RenderInstance.
struct GpuInstance
{
    math::Mat4 worldFromObject{1.0f};
    math::Mat3 normalFromObject{1.0f}; // math::normalMatrix(worldFromObject)
};
static_assert(sizeof(GpuInstance) == 100, "must match Instance in shaders/gbuffer.slang");

// PushConstants in gbuffer.slang: 104 bytes.
struct GBufferPushConstants
{
    math::Mat4 clipFromWorld{1.0f};
    u64 instances = 0; // Device::bufferAddress of this frame's GpuInstance array
    u64 vertices = 0;  // of the mesh's vertex buffer
    u64 materials = 0; // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
    f32 ambient = 0.0f;
    u32 flags = 0; // kInstanceMirrored
};
static_assert(sizeof(GBufferPushConstants) == 104, "must match PushConstants in shaders/gbuffer.slang");
static_assert(offsetof(GBufferPushConstants, instances) == 64 &&
                  offsetof(GBufferPushConstants, instance) == 88 &&
                  offsetof(GBufferPushConstants, flags) == 100,
              "must match PushConstants in shaders/gbuffer.slang");

// PushConstants in gbuffer_view.slang: 28 bytes.
struct GBufferViewPushConstants
{
    u32 albedo = 0; // Device::textureIndex of each target
    u32 normal = 0;
    u32 material = 0;
    u32 depth = 0;
    u32 view = 0; // GBufferView
    f32 nearPlane = 0.0f;
    f32 depthRange = 0.0f;
};
static_assert(sizeof(GBufferViewPushConstants) == 28,
              "must match PushConstants in shaders/gbuffer_view.slang");

} // namespace kay::render
