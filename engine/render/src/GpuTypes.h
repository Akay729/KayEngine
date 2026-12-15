// SPDX-License-Identifier: MIT
// Private to render: the C++ mirrors of what the shaders read from buffers and push constants, in the scalar
// layout: shaders/common/frame.slang, shaders/common/gbuffer.slang, shaders/gbuffer.slang,
// shaders/gbuffer_view.slang, shaders/ambient_occlusion.slang, shaders/lighting.slang and
// shaders/fullscreen.slang. Change both sides together: the asserts below catch a size or an offset that
// moved on this side only.
#pragma once

#include <array>
#include <cstddef>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::render
{

// FrameConstants in common/frame.slang: 412 bytes, written once per frame by FrameConstantsBuffer.
struct FrameConstants
{
    math::Mat4 viewFromWorld{1.0f};
    math::Mat4 clipFromView{1.0f};
    math::Mat4 clipFromWorld{1.0f}; // clipFromView * viewFromWorld
    math::Mat4 worldFromView{1.0f};
    math::Mat4 viewFromClip{1.0f};
    math::Mat4 worldFromClip{1.0f};
    math::Vec3 cameraPosition{0.0f};
    f32 nearPlane = 0.0f;
    std::array<u32, 2> sceneSize = {0, 0};
    u32 frameNumber = 0;
};
static_assert(sizeof(FrameConstants) == 412, "must match FrameConstants in shaders/common/frame.slang");
static_assert(offsetof(FrameConstants, clipFromWorld) == 128 &&
                  offsetof(FrameConstants, worldFromClip) == 320 &&
                  offsetof(FrameConstants, cameraPosition) == 384 &&
                  offsetof(FrameConstants, nearPlane) == 396 && offsetof(FrameConstants, sceneSize) == 400 &&
                  offsetof(FrameConstants, frameNumber) == 408,
              "must match FrameConstants in shaders/common/frame.slang");

// common/gbuffer.slang: a material slot without a texture, or a pass without one of its textures, and the
// bits of GpuMaterial::flags.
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

// PushConstants in gbuffer.slang: 44 bytes, and 4 more that the alignment of the u64 adds here.
struct GBufferPushConstants
{
    u64 frame = 0;     // Device::bufferAddress of this frame's FrameConstants
    u64 instances = 0; // of this frame's GpuInstance array
    u64 vertices = 0;  // of the mesh's vertex buffer
    u64 materials = 0; // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
    u32 flags = 0;  // kInstanceMirrored
    u32 unused = 0; // the padding, written so that no byte pushed is left undefined
};
static_assert(sizeof(GBufferPushConstants) == 48, "must match PushConstants in shaders/gbuffer.slang");
static_assert(offsetof(GBufferPushConstants, instances) == 8 &&
                  offsetof(GBufferPushConstants, instance) == 32 &&
                  offsetof(GBufferPushConstants, flags) == 40,
              "must match PushConstants in shaders/gbuffer.slang");

// PushConstants in gbuffer_view.slang: 36 bytes, and 4 more that the alignment of the u64 adds here.
struct GBufferViewPushConstants
{
    u64 frame = 0;  // Device::bufferAddress of this frame's FrameConstants
    u32 albedo = 0; // Device::textureIndex of each target
    u32 normal = 0;
    u32 material = 0;
    u32 depth = 0;
    u32 ambientOcclusion = kNoTexture; // of the filtered ambient occlusion, if it is computed
    u32 view = 0;                      // GBufferView
    f32 depthRange = 0.0f;
    u32 unused = 0; // the padding, written so that no byte pushed is left undefined
};
static_assert(sizeof(GBufferViewPushConstants) == 40,
              "must match PushConstants in shaders/gbuffer_view.slang");
static_assert(offsetof(GBufferViewPushConstants, albedo) == 8 &&
                  offsetof(GBufferViewPushConstants, ambientOcclusion) == 24 &&
                  offsetof(GBufferViewPushConstants, view) == 28 &&
                  offsetof(GBufferViewPushConstants, depthRange) == 32,
              "must match PushConstants in shaders/gbuffer_view.slang");

// PushConstants in ambient_occlusion.slang: 40 bytes, the same for its two passes.
struct AmbientOcclusionPushConstants
{
    u64 frame = 0;  // Device::bufferAddress of this frame's FrameConstants
    u32 depth = 0;  // Device::textureIndex of the targets of the G-buffer
    u32 normal = 0; // the first pass
    u32 source = 0; // the filter: the same of the image the first pass drew
    u32 scale = 1;  // pixels of the G-buffer for each pixel of that image, on each side: 1 or 2
    u32 sliceCount = 0;
    u32 stepCount = 0;
    f32 radius = 0.0f;    // meters
    f32 intensity = 0.0f; // the filter
};
static_assert(sizeof(AmbientOcclusionPushConstants) == 40,
              "must match PushConstants in shaders/ambient_occlusion.slang");
static_assert(offsetof(AmbientOcclusionPushConstants, depth) == 8 &&
                  offsetof(AmbientOcclusionPushConstants, source) == 16 &&
                  offsetof(AmbientOcclusionPushConstants, sliceCount) == 24 &&
                  offsetof(AmbientOcclusionPushConstants, radius) == 32 &&
                  offsetof(AmbientOcclusionPushConstants, intensity) == 36,
              "must match PushConstants in shaders/ambient_occlusion.slang");

// lighting.slang: the values of Light::type (kLight*), those of assets::LightType.
inline constexpr u32 kLightDirectional = 0;
inline constexpr u32 kLightPoint = 1;
inline constexpr u32 kLightSpot = 2;

// Light in lighting.slang: 52 bytes, one RenderLight as the pass reads it (LightingPass fills it).
struct GpuLight
{
    math::Vec3 position{0.0f};  // meters; point and spot lights
    f32 invRangeSquared = 0.0f; // 1 / range², 0 for a light without a range
    math::Vec3 direction{0.0f}; // unit vector the light shines along; spot and directional lights
    f32 spotScale = 0.0f;       // spotAttenuation in common/brdf.slang: 0 for the other lights
    math::Vec3 intensity{0.0f}; // linear color × intensity: candela, lux for a directional light
    f32 spotOffset = 1.0f;      // 1 for the other lights
    u32 type = kLightPoint;     // kLight*
};
static_assert(sizeof(GpuLight) == 52, "must match Light in shaders/lighting.slang");
static_assert(offsetof(GpuLight, direction) == 16 && offsetof(GpuLight, intensity) == 32 &&
                  offsetof(GpuLight, spotOffset) == 44 && offsetof(GpuLight, type) == 48,
              "must match Light in shaders/lighting.slang");

// PushConstants in lighting.slang: 48 bytes.
struct LightingPushConstants
{
    u64 frame = 0;      // Device::bufferAddress of this frame's FrameConstants
    u64 lights = 0;     // of this frame's GpuLight array
    u32 lightCount = 0; // at most LightingPass::kMaxLights
    u32 albedo = 0;     // Device::textureIndex of each target of the G-buffer
    u32 normal = 0;
    u32 material = 0;
    u32 depth = 0;
    u32 ambientOcclusion = kNoTexture; // the same of the filtered ambient occlusion, if it is computed
    f32 ambientLuminance = 0.0f;       // cd/m²
    u32 multipleBounces = 0;           // 1: multiBounceOcclusion in common/brdf.slang
};
static_assert(sizeof(LightingPushConstants) == 48, "must match PushConstants in shaders/lighting.slang");
static_assert(offsetof(LightingPushConstants, lightCount) == 16 &&
                  offsetof(LightingPushConstants, depth) == 32 &&
                  offsetof(LightingPushConstants, ambientOcclusion) == 36 &&
                  offsetof(LightingPushConstants, ambientLuminance) == 40 &&
                  offsetof(LightingPushConstants, multipleBounces) == 44,
              "must match PushConstants in shaders/lighting.slang");

// PushConstants in fullscreen.slang, the pass "Output": 4 bytes.
struct OutputPushConstants
{
    u32 sourceTexture = 0; // Device::textureIndex of the image to copy
};
static_assert(sizeof(OutputPushConstants) == 4, "must match PushConstants in shaders/fullscreen.slang");

} // namespace kay::render
