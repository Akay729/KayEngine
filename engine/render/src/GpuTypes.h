// SPDX-License-Identifier: MIT
// Private to render: the C++ mirrors of what the shaders read from buffers and push constants, in the scalar
// layout: the modules of shaders/common/ and the shaders of the passes.
// Change both sides together: the asserts below catch a size or an offset that moved on this side only.
#pragma once

#include <array>
#include <cstddef>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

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
    math::Mat4 unjitteredClipFromWorld{1.0f}; // clipFromWorld without the jitter
    math::Mat4 previousClipFromWorld{1.0f};   // the frame before's, without the jitter
    math::Vec2 jitter{0.0f};                  // how far the projection moves the image, in pixels
    std::array<u32, 2> textureSize = {0, 0};  // of the textures that hold the image: at least sceneSize
    f32 mipBias = 0.0f;                       // added to the mip level of the materials' textures
};
static_assert(sizeof(FrameConstants) == 560, "must match FrameConstants in shaders/common/frame.slang");
static_assert(offsetof(FrameConstants, clipFromWorld) == 128 &&
                  offsetof(FrameConstants, worldFromClip) == 320 &&
                  offsetof(FrameConstants, cameraPosition) == 384 &&
                  offsetof(FrameConstants, nearPlane) == 396 && offsetof(FrameConstants, sceneSize) == 400 &&
                  offsetof(FrameConstants, frameNumber) == 408 &&
                  offsetof(FrameConstants, unjitteredClipFromWorld) == 412 &&
                  offsetof(FrameConstants, previousClipFromWorld) == 476 &&
                  offsetof(FrameConstants, jitter) == 540 && offsetof(FrameConstants, textureSize) == 548 &&
                  offsetof(FrameConstants, mipBias) == 556,
              "must match FrameConstants in shaders/common/frame.slang");

// common/gbuffer.slang: the largest value the passes write into hdr, half of the largest of its format: the
// emitted light and the reflected one added to it stay finite.
inline constexpr f32 kMaxHdr = 32752.0f;

// common/bindless.slang: a material slot without a texture, or a pass without one of its textures; and the
// bits of GpuMaterial::flags, in common/gbuffer.slang.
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

// Instance in common/mesh.slang: 164 bytes, the frame's data of one RenderInstance.
struct GpuInstance
{
    math::Mat4 worldFromObject{1.0f};
    math::Mat3 normalFromObject{1.0f};        // math::normalMatrix(worldFromObject)
    math::Mat4 previousWorldFromObject{1.0f}; // RenderInstance::previousWorld, or worldFromObject
};
static_assert(sizeof(GpuInstance) == 164, "must match Instance in shaders/common/mesh.slang");
static_assert(offsetof(GpuInstance, previousWorldFromObject) == 100,
              "must match Instance in shaders/common/mesh.slang");

// DrawConstants in common/surface.slang: 48 bytes, what the push constants of the passes that draw the meshes
// with their materials start with.
struct GpuDrawConstants
{
    u64 frame = 0;     // Device::bufferAddress of this frame's FrameConstants
    u64 instances = 0; // of this frame's GpuInstance array
    u64 vertices = 0;  // of the mesh's vertex buffer
    u64 materials = 0; // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
    u32 flags = 0;            // kInstanceMirrored
    f32 emissiveScale = 1.0f; // RenderSettings::emissiveScale
};
static_assert(sizeof(GpuDrawConstants) == 48, "must match DrawConstants in shaders/common/surface.slang");
static_assert(offsetof(GpuDrawConstants, instances) == 8 && offsetof(GpuDrawConstants, instance) == 32 &&
                  offsetof(GpuDrawConstants, flags) == 40 && offsetof(GpuDrawConstants, emissiveScale) == 44,
              "must match DrawConstants in shaders/common/surface.slang");

// LightmapPlace in common/lightmap.slang: 24 bytes, where an object has its lightmap.
struct GpuLightmapPlace
{
    math::Vec2 scale{0.0f}; // from the uvs of the mesh's layout, from 0 to 1, to those of the page
    math::Vec2 offset{0.0f};
    u32 light = kNoTexture; // Device::textureIndex of the two images of the page
    u32 direction = kNoTexture;
};
static_assert(sizeof(GpuLightmapPlace) == 24 && offsetof(GpuLightmapPlace, light) == 16,
              "must match LightmapPlace in shaders/common/lightmap.slang");

// AmbientLight in common/probes.slang: 108 bytes, one of RenderView::ambientLights divided by pi.
struct GpuAmbientLight
{
    std::array<math::Vec3, math::kHarmonicCount> coefficients{};
};
static_assert(sizeof(GpuAmbientLight) == 108, "must match AmbientLight in shaders/common/probes.slang");

// PushConstants in gbuffer.slang: 84 bytes, and 4 that nobody reads.
struct GBufferPushConstants
{
    GpuDrawConstants draw;
    // Only in the frames that show lightmaps:
    u64 lightmapUvs = 0;    // Device::bufferAddress of the mesh's GpuMesh::lightmapUvs, or any valid one
    u64 lightmapPlaces = 0; // of the table of GpuLightmaps
    u64 ambientLights = 0;  // FrameGeometry::ambientLightData
    u32 lightmap = 0;       // into the table; 0 without a lightmap
    u32 ambientLight = 0;   // into ambientLights; 0 without one
    // In every frame:
    u32 samples = 1; // of the targets
};
static_assert(sizeof(GBufferPushConstants) == 88 && offsetof(GBufferPushConstants, lightmapUvs) == 48 &&
                  offsetof(GBufferPushConstants, ambientLights) == 64 &&
                  offsetof(GBufferPushConstants, lightmap) == 72 &&
                  offsetof(GBufferPushConstants, ambientLight) == 76 &&
                  offsetof(GBufferPushConstants, samples) == 80,
              "must match PushConstants in shaders/gbuffer.slang");

// PushConstants in shadow.slang: 96 bytes.
struct ShadowPushConstants
{
    math::Mat4 shadowFromWorld{1.0f}; // the light's view and projection
    u64 instances = 0;                // Device::bufferAddress of this frame's GpuInstance array
    u64 vertices = 0;                 // of the mesh's vertex buffer
    u64 materials = 0;                // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
};
static_assert(sizeof(ShadowPushConstants) == 96, "must match PushConstants in shaders/shadow.slang");
static_assert(offsetof(ShadowPushConstants, instances) == 64 && offsetof(ShadowPushConstants, instance) == 88,
              "must match PushConstants in shaders/shadow.slang");

// PushConstants in picking.slang: 104 bytes.
struct PickingPushConstants
{
    math::Mat4 clipFromWorld{1.0f}; // the camera's view and projection, narrowed to a pixel
    u64 instances = 0;              // Device::bufferAddress of this frame's GpuInstance array
    u64 vertices = 0;               // of the mesh's vertex buffer
    u64 materials = 0;              // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
    u32 number = 0; // RenderInstance::id, plus 1
    u32 transparent = 0;
};
static_assert(sizeof(PickingPushConstants) == 104, "must match PushConstants in shaders/picking.slang");
static_assert(offsetof(PickingPushConstants, instances) == 64 &&
                  offsetof(PickingPushConstants, instance) == 88 &&
                  offsetof(PickingPushConstants, number) == 96,
              "must match PushConstants in shaders/picking.slang");

// PushConstants in lightmap_view.slang: 120 bytes.
struct LightmapViewPushConstants
{
    math::Mat4 clipFromWorld{1.0f};
    u64 instances = 0;   // Device::bufferAddress of this frame's GpuInstance array
    u64 vertices = 0;    // of the mesh's vertex buffer
    u64 lightmapUvs = 0; // of the mesh's GpuMesh::lightmapUvs, or any valid address when the sides are 0
    u64 materials = 0;   // of GpuAssets' GpuMaterial table
    u32 instance = 0;
    u32 material = 0;
    u32 lightmapWidth = 0; // in texels; 0 without a layout
    u32 lightmapHeight = 0;
    u32 number = 0; // RenderInstance::id, for the tint
    u32 unused = 0; // the padding, written so that no byte pushed is left undefined
};
static_assert(sizeof(LightmapViewPushConstants) == 120,
              "must match PushConstants in shaders/lightmap_view.slang");
static_assert(offsetof(LightmapViewPushConstants, instances) == 64 &&
                  offsetof(LightmapViewPushConstants, lightmapUvs) == 80 &&
                  offsetof(LightmapViewPushConstants, instance) == 96 &&
                  offsetof(LightmapViewPushConstants, lightmapWidth) == 104 &&
                  offsetof(LightmapViewPushConstants, number) == 112,
              "must match PushConstants in shaders/lightmap_view.slang");

// ReadPushConstants in picking.slang: 16 bytes.
struct PickingReadPushConstants
{
    u64 result = 0;  // Device::bufferAddress of two floats
    u32 numbers = 0; // Device::textureIndex
    u32 depth = 0;
};
static_assert(sizeof(PickingReadPushConstants) == 16,
              "must match ReadPushConstants in shaders/picking.slang");

// PushConstants in gbuffer_view.slang: 80 bytes.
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
    u32 shadowMap = kNoTexture; // of the shadow map, if there is one
    f32 shadowNearPlane = 0.0f; // of the light's projection, in meters
    u32 velocity = kNoTexture;  // of the velocity target, if it is computed
    // Of the G-buffer: with more than 1, albedo, normal, material and velocity are multisampled, and depth is
    // their sample 0, resolved.
    u32 samples = 1;
    u32 multisampledDepth = kNoTexture; // of the multisampled depth, with more than one sample
    u64 clusters = 0;                   // Device::bufferAddress of the lists of the clusters
    u32 clusterMaxLights = 0;           // LightClusters::maxLights; 0: without clusters
    u32 lightCount = 0;                 // the lights that every pixel computes, besides those of its cluster
    u32 indirect = kNoTexture;          // of the light of the lightmaps, if the frame shows them
    u32 unused = 0;                     // the padding, written so that no byte pushed is left undefined
};
static_assert(sizeof(GBufferViewPushConstants) == 80,
              "must match PushConstants in shaders/gbuffer_view.slang");
static_assert(offsetof(GBufferViewPushConstants, albedo) == 8 &&
                  offsetof(GBufferViewPushConstants, ambientOcclusion) == 24 &&
                  offsetof(GBufferViewPushConstants, view) == 28 &&
                  offsetof(GBufferViewPushConstants, depthRange) == 32 &&
                  offsetof(GBufferViewPushConstants, shadowMap) == 36 &&
                  offsetof(GBufferViewPushConstants, shadowNearPlane) == 40 &&
                  offsetof(GBufferViewPushConstants, velocity) == 44 &&
                  offsetof(GBufferViewPushConstants, samples) == 48 &&
                  offsetof(GBufferViewPushConstants, clusters) == 56 &&
                  offsetof(GBufferViewPushConstants, clusterMaxLights) == 64 &&
                  offsetof(GBufferViewPushConstants, indirect) == 72,
              "must match PushConstants in shaders/gbuffer_view.slang");

// PushConstants in ambient_occlusion.slang: 48 bytes, the same for all of its passes.
struct AmbientOcclusionPushConstants
{
    u64 frame = 0; // Device::bufferAddress of this frame's FrameConstants
    u32 depth = 0; // Device::textureIndex of the G-buffer's depth
    // The first pass: of normals as large as its image, the G-buffer's or at half resolution the copy the
    // pass "AmbientOcclusionDepth" makes; that pass: of the G-buffer's.
    u32 normal = 0;
    u32 source = 0; // the filter and the upsampling: the image of the pass before
    u32 scale = 1;  // pixels of the G-buffer for each pixel of the first pass's image, on each side: 1 or 2
    u32 sliceCount = 0;
    u32 stepCount = 0;
    f32 radius = 0.0f;     // meters
    f32 intensity = 0.0f;  // the last pass, the filter or the upsampling: exponent of the result
    u32 normalSamples = 1; // of `normal`: with more than 1 the passes read its sample 0
    u32 halfDepth = 0;     // at half resolution: the copy of the depth the pass "AmbientOcclusionDepth" makes
};
static_assert(sizeof(AmbientOcclusionPushConstants) == 48,
              "must match PushConstants in shaders/ambient_occlusion.slang");
static_assert(offsetof(AmbientOcclusionPushConstants, depth) == 8 &&
                  offsetof(AmbientOcclusionPushConstants, source) == 16 &&
                  offsetof(AmbientOcclusionPushConstants, sliceCount) == 24 &&
                  offsetof(AmbientOcclusionPushConstants, radius) == 32 &&
                  offsetof(AmbientOcclusionPushConstants, intensity) == 36 &&
                  offsetof(AmbientOcclusionPushConstants, normalSamples) == 40 &&
                  offsetof(AmbientOcclusionPushConstants, halfDepth) == 44,
              "must match PushConstants in shaders/ambient_occlusion.slang");

// lighting.slang: the values of Light::type (kLight*), those of assets::LightType.
inline constexpr u32 kLightDirectional = 0;
inline constexpr u32 kLightPoint = 1;
inline constexpr u32 kLightSpot = 2;

// Light in common/lights.slang: 52 bytes, one RenderLight as the pass reads it (LightingPass fills it).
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
static_assert(sizeof(GpuLight) == 52, "must match Light in shaders/common/lights.slang");
static_assert(offsetof(GpuLight, direction) == 16 && offsetof(GpuLight, intensity) == 32 &&
                  offsetof(GpuLight, spotOffset) == 44 && offsetof(GpuLight, type) == 48,
              "must match Light in shaders/common/lights.slang");

// Shadow in common/lights.slang: 80 bytes, the shadow map of the light that casts the shadow.
struct GpuShadow
{
    math::Mat4 shadowFromWorld{1.0f}; // the light's view and projection, with which the map was drawn
    u32 shadowMap = kNoTexture;       // Device::textureIndex
    u32 filter = 0;                   // ShadowFilter
    f32 normalOffset = 0.0f;          // meters along the normal for each meter of distance from the light
    f32 texelSize = 0.0f;             // one texel, in texture coordinates
};
static_assert(sizeof(GpuShadow) == 80, "must match Shadow in shaders/common/lights.slang");
static_assert(offsetof(GpuShadow, shadowMap) == 64 && offsetof(GpuShadow, texelSize) == 76,
              "must match Shadow in shaders/common/lights.slang");

// ReflectionProbe in common/reflections.slang: 88 bytes.
struct GpuReflectionProbe
{
    math::Vec3 axisX{1.0f, 0.0f, 0.0f}; // of the box, unit vectors in the world
    math::Vec3 axisY{0.0f, 1.0f, 0.0f};
    math::Vec3 axisZ{0.0f, 0.0f, 1.0f};
    math::Vec3 center{0.0f}; // of the box, in the world
    math::Vec3 halfSize{0.0f};
    math::Vec3 position{0.0f};   // where the cubemap was drawn from, in the world
    f32 fade = 1.0f;             // meters; not 0
    f32 inverseLuminance = 0.0f; // 1 / the mean luminance of the cubemap, or 0
    f32 lastLevel = 0.0f;        // of the cubemap
    u32 texture = kNoTexture;    // Device::textureIndex, of a cubemap
};
static_assert(sizeof(GpuReflectionProbe) == 88 && offsetof(GpuReflectionProbe, fade) == 72 &&
                  offsetof(GpuReflectionProbe, texture) == 84,
              "must match ReflectionProbe in shaders/common/reflections.slang");

// LightData in common/lights.slang: 96 bytes, what the passes that light surfaces need besides the lights.
struct GpuLightData
{
    GpuShadow shadow;
    u32 dfg = kNoTexture; // Device::textureIndex of the table of DfgTable.h
    u32 reflectionCount = 0;
    u64 reflections = 0; // of this frame's GpuReflectionProbe array
};
static_assert(sizeof(GpuLightData) == 96 && offsetof(GpuLightData, dfg) == 80 &&
                  offsetof(GpuLightData, reflections) == 88,
              "must match LightData in shaders/common/lights.slang");

// GpuSceneLights::shadowLight when no light casts a shadow.
inline constexpr u32 kNoShadow = 0xFFFF'FFFFu;

// SceneLights in common/lights.slang: 56 bytes, all that lights the surfaces of a frame.
struct GpuSceneLights
{
    u64 lights = 0;            // Device::bufferAddress of this frame's GpuLight array
    u64 data = 0;              // of this frame's GpuLightData
    u64 clusters = 0;          // of the lists of the clusters
    u64 directionalLights = 0; // of the numbers of the directional lights, which no list has
    u32 lightCount = 0;        // at most LightingPass::kMaxLights
    u32 directionalCount = 0;
    u32 clusterMaxLights = 0;    // LightClusters::maxLights; 0: every pixel computes all the lights
    u32 shadowLight = kNoShadow; // the light that casts the shadow, into the lights
    f32 ambientLuminance = 0.0f; // cd/m²
    u32 multipleBounces = 0;     // 1: multiBounceOcclusion in common/brdf.slang
};
static_assert(sizeof(GpuSceneLights) == 56, "must match SceneLights in shaders/common/lights.slang");
static_assert(offsetof(GpuSceneLights, data) == 8 && offsetof(GpuSceneLights, clusters) == 16 &&
                  offsetof(GpuSceneLights, directionalLights) == 24 &&
                  offsetof(GpuSceneLights, lightCount) == 32 &&
                  offsetof(GpuSceneLights, clusterMaxLights) == 40 &&
                  offsetof(GpuSceneLights, shadowLight) == 44 &&
                  offsetof(GpuSceneLights, ambientLuminance) == 48,
              "must match SceneLights in shaders/common/lights.slang");

// LightingPushConstants::flags: with MSAA every pixel is an edge, computed sample by sample.
inline constexpr u32 kLightingEverySample = 1;

// ClusterLight in light_clusters.slang: 40 bytes, a point or spot light in the camera's space.
struct GpuClusterLight
{
    math::Vec3 position{0.0f};
    f32 radius = 0.0f; // lightReach
    math::Vec3 direction{0.0f};
    f32 cosOuter = -2.0f; // of a spot light's outerConeAngle; kNoCone, the default, for a point light
    f32 sinOuter = 0.0f;
    u32 light = 0; // into the lights of the view
};
static_assert(sizeof(GpuClusterLight) == 40, "must match ClusterLight in shaders/light_clusters.slang");
static_assert(offsetof(GpuClusterLight, direction) == 16 && offsetof(GpuClusterLight, light) == 36,
              "must match ClusterLight in shaders/light_clusters.slang");

// ClusterStatistics in light_clusters.slang: 12 bytes.
struct GpuClusterStatistics
{
    u32 most = 0;
    u32 overflowed = 0;
    u32 entries = 0;
};
static_assert(sizeof(GpuClusterStatistics) == 12,
              "must match ClusterStatistics in shaders/light_clusters.slang");

// PushConstants in light_clusters.slang: 40 bytes.
struct LightClustersPushConstants
{
    u64 frame = 0;      // Device::bufferAddress of this frame's FrameConstants
    u64 lights = 0;     // of this frame's GpuClusterLight array
    u64 clusters = 0;   // of the lists
    u64 statistics = 0; // of this frame's GpuClusterStatistics
    u32 lightCount = 0;
    u32 maxLights = 0; // that a list holds
};
static_assert(sizeof(LightClustersPushConstants) == 40,
              "must match PushConstants in shaders/light_clusters.slang");
static_assert(offsetof(LightClustersPushConstants, clusters) == 16 &&
                  offsetof(LightClustersPushConstants, lightCount) == 32,
              "must match PushConstants in shaders/light_clusters.slang");

// PushConstants in lighting.slang: 104 bytes.
struct LightingPushConstants
{
    u64 frame = 0; // Device::bufferAddress of this frame's FrameConstants
    GpuSceneLights lights;
    u32 albedo = 0; // Device::textureIndex of each target of the G-buffer; multisampled ones with MSAA, the
    u32 normal = 0; // depth too
    u32 material = 0;
    u32 depth = 0;
    u32 ambientOcclusion = kNoTexture; // the same of the filtered ambient occlusion, if it is computed
    u32 emitted = kNoTexture;          // with MSAA: the multisampled hdr, with the emitted light
    u32 samples = 1;                   // of the G-buffer
    f32 exposure = 1.0f;               // with MSAA: of the frame before, for the weights of the samples
    u32 flags = 0;                     // kLightingEverySample
    u32 indirect = kNoTexture;         // of the light of the lightmaps, if the frame shows them
};
static_assert(sizeof(LightingPushConstants) == 104, "must match PushConstants in shaders/lighting.slang");
static_assert(offsetof(LightingPushConstants, lights) == 8 && offsetof(LightingPushConstants, albedo) == 64 &&
                  offsetof(LightingPushConstants, depth) == 76 &&
                  offsetof(LightingPushConstants, ambientOcclusion) == 80 &&
                  offsetof(LightingPushConstants, emitted) == 84 &&
                  offsetof(LightingPushConstants, samples) == 88 &&
                  offsetof(LightingPushConstants, exposure) == 92 &&
                  offsetof(LightingPushConstants, flags) == 96 &&
                  offsetof(LightingPushConstants, indirect) == 100,
              "must match PushConstants in shaders/lighting.slang");

// PushConstants in forward.slang: 116 bytes, and 4 that nobody reads.
struct ForwardPushConstants
{
    GpuDrawConstants draw;
    GpuSceneLights lights;
    u64 ambientLights = 0; // FrameGeometry::ambientLightData
    u32 ambientLight = 0;  // into ambientLights; 0 without one
};
static_assert(sizeof(ForwardPushConstants) == 120 && offsetof(ForwardPushConstants, lights) == 48 &&
                  offsetof(ForwardPushConstants, ambientLights) == 104 &&
                  offsetof(ForwardPushConstants, ambientLight) == 112,
              "must match PushConstants in shaders/forward.slang");

// exposure.slang: the side, in pixels, of the part of the image that one group of csHistogram covers (16
// threads, one every 2 pixels), and the bins.
inline constexpr u32 kExposureTileSize = 32;
inline constexpr u32 kExposureBinCount = 256;

// ExposureState in common/exposure.slang: 16 bytes.
struct GpuExposureState
{
    f32 ev100 = 0.0f;        // in use
    f32 meteredEv100 = 0.0f; // the one the image asks for
    f32 exposure = 1.0f;     // exposureFromEv100 of ev100
    u32 pixelCount = 0;
};
static_assert(sizeof(GpuExposureState) == 16, "must match ExposureState in shaders/common/exposure.slang");

// Exposure in exposure.slang: 1040 bytes, what ExposurePass keeps on the GPU from frame to frame.
struct GpuExposure
{
    std::array<u32, kExposureBinCount> histogram{};
    GpuExposureState state;
};
static_assert(sizeof(GpuExposure) == 1040, "must match Exposure in shaders/exposure.slang");
static_assert(offsetof(GpuExposure, state) == 1024, "must match Exposure in shaders/exposure.slang");

// PushConstants in exposure.slang: 56 bytes, the same for its two shaders.
struct ExposurePushConstants
{
    u64 exposure = 0;                 // Device::bufferAddress of the GpuExposure
    u64 readback = 0;                 // of this frame's GpuExposureState for the CPU
    u32 hdr = 0;                      // Device::textureIndex
    std::array<u32, 2> size = {0, 0}; // of hdr, in pixels
    f32 minEv100 = 0.0f;              // ExposureSettings, within their ranges
    f32 maxEv100 = 0.0f;
    f32 lowPercentile = 0.0f;
    f32 highPercentile = 1.0f;
    f32 toLight = 0.0f; // exp(-speed * time), toward a brighter scene and toward a darker one
    f32 toDark = 0.0f;
    u32 reset = 0; // 1: start from the exposure the image asks for
};
static_assert(sizeof(ExposurePushConstants) == 56, "must match PushConstants in shaders/exposure.slang");
static_assert(offsetof(ExposurePushConstants, hdr) == 16 && offsetof(ExposurePushConstants, size) == 20 &&
                  offsetof(ExposurePushConstants, minEv100) == 28 &&
                  offsetof(ExposurePushConstants, toLight) == 44 &&
                  offsetof(ExposurePushConstants, reset) == 52,
              "must match PushConstants in shaders/exposure.slang");

// common/tonemap.slang: the values of Tonemapper.
inline constexpr u32 kTonemapperPbrNeutral = 0;
inline constexpr u32 kTonemapperAces = 1;
inline constexpr u32 kTonemapperNone = 2;

// PushConstants in tonemap.slang: 68 bytes, and 4 more that the alignment of the u64 adds here.
struct TonemapPushConstants
{
    u64 automaticExposure = 0; // Device::bufferAddress of a GpuExposureState, never 0
    u32 sourceTexture = 0;     // Device::textureIndex of the image to show
    f32 exposure = 1.0f;       // multiplied by the one of automaticExposure
    u32 tonemapper = kTonemapperNone;
    u32 dithering = 0;               // 1: on
    u32 overlayTexture = kNoTexture; // of the image of the debug drawing, laid over the result
    f32 sharpness = 0.0f;            // TonemapParams::sharpness: 0 for none
    u32 storeLuma = 0;               // 1: TonemapParams::storeLuma
    std::array<f32, 2> sourceSize{}; // in pixels
    std::array<f32, 2> outputSize{};
    std::array<f32, 2> sourcePart = {1.0f, 1.0f}; // RenderGraph::usedPart
    std::array<f32, 2> overlayPart = {1.0f, 1.0f};
    u32 padding = 0;
};
static_assert(sizeof(TonemapPushConstants) == 72, "must match PushConstants in shaders/tonemap.slang");
static_assert(offsetof(TonemapPushConstants, sourceTexture) == 8 &&
                  offsetof(TonemapPushConstants, tonemapper) == 16 &&
                  offsetof(TonemapPushConstants, dithering) == 20 &&
                  offsetof(TonemapPushConstants, overlayTexture) == 24 &&
                  offsetof(TonemapPushConstants, sharpness) == 28 &&
                  offsetof(TonemapPushConstants, storeLuma) == 32 &&
                  offsetof(TonemapPushConstants, sourceSize) == 36 &&
                  offsetof(TonemapPushConstants, outputSize) == 44 &&
                  offsetof(TonemapPushConstants, sourcePart) == 52 &&
                  offsetof(TonemapPushConstants, overlayPart) == 60,
              "must match PushConstants in shaders/tonemap.slang");

// PushConstants in shaders/smaa.slang: 60 bytes.
struct SmaaPushConstants
{
    std::array<f32, 2> texelSize{}; // 1 / the size of the image
    std::array<f32, 2> size{};      // in pixels
    u32 areaTexture = 0;            // Device::textureIndex of the two tables of the reference
    u32 searchTexture = 0;
    u32 sourceTexture = 0;           // of the image, or of the edges for the second pass
    u32 secondTexture = 0;           // of the weights, for the last pass
    u32 overlayTexture = kNoTexture; // for the last pass, as in TonemapPushConstants
    f32 threshold = 0.0f;            // the contrast of an edge
    i32 maxSearchSteps = 0;          // along an edge, of two pixels each
    i32 maxDiagonalSteps = 0;        // along a diagonal, of one pixel; 0: no search for the diagonals
    f32 cornerRounding = 0.0f;       // from 0 to 100
    std::array<f32, 2> overlayPart = {1.0f, 1.0f};
};
static_assert(sizeof(SmaaPushConstants) == 60 && offsetof(SmaaPushConstants, areaTexture) == 16 &&
                  offsetof(SmaaPushConstants, overlayTexture) == 32 &&
                  offsetof(SmaaPushConstants, cornerRounding) == 48 &&
                  offsetof(SmaaPushConstants, overlayPart) == 52,
              "must match PushConstants in shaders/smaa.slang");

// PushConstants in shaders/fxaa.slang: 40 bytes.
struct FxaaPushConstants
{
    u32 sourceTexture = 0;           // Device::textureIndex of the image, with its luma in the alpha
    u32 overlayTexture = kNoTexture; // as in TonemapPushConstants
    std::array<f32, 2> texelSize{};  // 1 / the size of the image
    f32 edgeThreshold = 0.0f;        // the contrast of an edge, as a fraction of the brightest luma
    f32 minEdgeThreshold = 0.0f;     // and at least this
    f32 subpixel = 0.0f;             // how much a pixel unlike its neighbors moves toward them
    u32 quality = 0;                 // the index of a FxaaQuality
    std::array<f32, 2> overlayPart = {1.0f, 1.0f};
};
static_assert(sizeof(FxaaPushConstants) == 40 && offsetof(FxaaPushConstants, texelSize) == 8 &&
                  offsetof(FxaaPushConstants, edgeThreshold) == 16 &&
                  offsetof(FxaaPushConstants, quality) == 28 &&
                  offsetof(FxaaPushConstants, overlayPart) == 32,
              "must match PushConstants in shaders/fxaa.slang");

// PushConstants in shaders/taa.slang: 128 bytes.
struct TaaPushConstants
{
    u64 frame = 0;                      // FrameConstantsBuffer::write
    u32 currentTexture = 0;             // Device::textureIndex of hdr
    u32 historyTexture = 0;             // of the image the pass wrote in the frame before
    u32 velocityTexture = 0;            // of the velocity of the pass "GBuffer"
    u32 depthTexture = 0;               // of the depth of the G-buffer
    u32 outputTexture = 0;              // of the image the pass writes, as a storage texture
    f32 exposure = 1.0f;                // about that of the frame before: how bright a color is on the screen
    f32 currentWeight = 1.0f;           // how much the current frame counts: 1 without a history
    std::array<f32, 9> filterWeights{}; // taaFilterWeights of the jitter of this frame
    // Three rows, of 4 numbers each, that take a point of this frame's clip space to where the history has
    // it: u, v and w, with uv = (u, v) / w. From UpscalerParams::previousClipFromClip.
    std::array<f32, 12> historyFromClip{};
    u32 cameraMoved = 0;              // 0: what stands still has no velocity
    u32 reactiveTexture = kNoTexture; // of UpscalerParams::reactive, if there is one
};
static_assert(sizeof(TaaPushConstants) == 128, "must match PushConstants in shaders/taa.slang");
static_assert(
    offsetof(TaaPushConstants, currentTexture) == 8 && offsetof(TaaPushConstants, historyTexture) == 12 &&
        offsetof(TaaPushConstants, velocityTexture) == 16 && offsetof(TaaPushConstants, depthTexture) == 20 &&
        offsetof(TaaPushConstants, outputTexture) == 24 && offsetof(TaaPushConstants, exposure) == 28 &&
        offsetof(TaaPushConstants, currentWeight) == 32 && offsetof(TaaPushConstants, filterWeights) == 36 &&
        offsetof(TaaPushConstants, historyFromClip) == 72 && offsetof(TaaPushConstants, cameraMoved) == 120 &&
        offsetof(TaaPushConstants, reactiveTexture) == 124,
    "must match PushConstants in shaders/taa.slang");

// The levels of the pyramid of FSR 3.1: kMipLevels in shaders/fsr3/callbacks.slang.
inline constexpr u32 kFsr3MipLevels = 6;

// Fsr3Constants in shaders/fsr3/callbacks.slang: what the passes of Fsr3Upscaler read of the frame. The first
// 148 bytes, and their defaults, are those of AMD's Fsr3UpscalerConstants.
struct Fsr3Constants
{
    std::array<i32, 2> renderSize{}; // the 3D image, in pixels
    std::array<i32, 2> previousRenderSize{};
    std::array<i32, 2> upscaleSize{}; // the output
    std::array<i32, 2> previousUpscaleSize{};
    std::array<i32, 2> maxRenderSize{}; // the textures that hold the 3D image: renderSize or more
    std::array<i32, 2> maxUpscaleSize{};
    // A depth d is at y / (d - x) meters; z and w, the tangents of half the angles that the camera sees.
    std::array<f32, 4> deviceToViewDepth{};
    std::array<f32, 2> jitter{}; // in pixels of the 3D image
    std::array<f32, 2> previousJitter{};
    std::array<f32, 2> motionVectorScale{1.0f, 1.0f}; // the velocity is already in parts of the image
    std::array<f32, 2> downscaleFactor{1.0f, 1.0f};   // renderSize / upscaleSize
    std::array<f32, 2> jitterCancellation{};          // the velocity has no jitter
    f32 tanHalfFov = 1.0f;
    f32 jitterSequenceLength = 8.0f;
    f32 deltaTime = 0.0f;        // seconds
    f32 deltaPreExposure = 1.0f; // the colors are not exposed
    f32 viewSpaceToMeters = 1.0f;
    f32 frameIndex = 0.0f; // of the history: 0 when it starts over
    f32 velocityFactor = 1.0f;
    f32 reactivenessScale = 1.0f;
    f32 shadingChangeScale = 1.0f;
    f32 accumulationAddedPerFrame = 1.0f / 3.0f;
    f32 minDisocclusionAccumulation = -1.0f / 3.0f;
    f32 exposure = 1.0f; // UpscalerParams::exposure
    u32 mipCount = 0;    // of AMD's downsampler
    u32 workGroupCount = 0;
    std::array<f32, 12> historyFromClip{}; // historyFromClip in HistoryFromClip.h
    u32 cameraMoved = 0;                   // 0: what stands still has no velocity
};
static_assert(sizeof(Fsr3Constants) == 212, "must match Fsr3Constants in shaders/fsr3/callbacks.slang");
static_assert(offsetof(Fsr3Constants, deviceToViewDepth) == 48 && offsetof(Fsr3Constants, jitter) == 64 &&
                  offsetof(Fsr3Constants, downscaleFactor) == 88 &&
                  offsetof(Fsr3Constants, tanHalfFov) == 104 && offsetof(Fsr3Constants, deltaTime) == 112 &&
                  offsetof(Fsr3Constants, frameIndex) == 124 &&
                  offsetof(Fsr3Constants, velocityFactor) == 128 &&
                  offsetof(Fsr3Constants, exposure) == 148 && offsetof(Fsr3Constants, mipCount) == 152 &&
                  offsetof(Fsr3Constants, historyFromClip) == 160 &&
                  offsetof(Fsr3Constants, cameraMoved) == 208,
              "must match Fsr3Constants in shaders/fsr3/callbacks.slang");

// Fsr3PushConstants in shaders/fsr3/callbacks.slang, whose comments say what each texture holds: the same for
// every pass.
struct Fsr3PushConstants
{
    u64 constants = 0; // the address of an Fsr3Constants
    // Device::textureIndex of each texture, or kNoTexture where there is none.
    u32 color = kNoTexture;
    u32 depth = kNoTexture;
    u32 velocity = kNoTexture;
    u32 reactive = kNoTexture;
    u32 dilatedVelocity = kNoTexture;
    u32 dilatedDepth = kNoTexture;
    u32 reconstructedDepth = kNoTexture;
    u32 farthestDepth = kNoTexture;
    u32 farthestDepthHalf = kNoTexture;
    u32 luma = kNoTexture;
    u32 previousLuma = kNoTexture;
    u32 lumaHistory = kNoTexture;
    u32 previousLumaHistory = kNoTexture;
    u32 accumulation = kNoTexture;
    u32 previousAccumulation = kNoTexture;
    u32 shadingChange = kNoTexture;
    u32 newLocks = kNoTexture;
    u32 reactiveMasks = kNoTexture;
    u32 lumaInstability = kNoTexture;
    u32 frameInfo = kNoTexture;
    u32 counter = kNoTexture;
    u32 output = kNoTexture;
    u32 history = kNoTexture;
    std::array<u32, kFsr3MipLevels> pyramid{};
    u32 padding = 0; // the shader's struct ends at 124
};
static_assert(sizeof(Fsr3PushConstants) == 128 && offsetof(Fsr3PushConstants, color) == 8 &&
                  offsetof(Fsr3PushConstants, luma) == 44 &&
                  offsetof(Fsr3PushConstants, shadingChange) == 68 &&
                  offsetof(Fsr3PushConstants, history) == 96 && offsetof(Fsr3PushConstants, pyramid) == 100,
              "must match Fsr3PushConstants in shaders/fsr3/callbacks.slang");

// PushConstants in sgsr2.slang: 112 bytes, the two passes of Sgsr2Upscaler.
struct Sgsr2PushConstants
{
    u64 frame = 0;                         // FrameConstantsBuffer::write
    std::array<f32, 12> historyFromClip{}; // historyFromClip in HistoryFromClip.h
    std::array<u32, 2> outputSize{};
    // Device::textureIndex of each texture, or kNoTexture where there is none.
    u32 currentTexture = kNoTexture;
    u32 velocityTexture = kNoTexture;
    u32 depthTexture = kNoTexture;
    u32 reactiveTexture = kNoTexture;
    u32 colorTexture = kNoTexture;  // what the first pass makes of the colors
    u32 motionTexture = kNoTexture; // and of the velocity and the depth
    u32 historyTexture = kNoTexture;
    u32 outputTexture = kNoTexture;
    f32 exposure = 1.0f;    // UpscalerParams::exposure
    f32 tanHalfView = 1.0f; // across
    u32 cameraMoved = 0;    // 0: what stands still has no velocity
    u32 hasHistory = 0;
};
static_assert(sizeof(Sgsr2PushConstants) == 112 && offsetof(Sgsr2PushConstants, historyFromClip) == 8 &&
                  offsetof(Sgsr2PushConstants, outputSize) == 56 &&
                  offsetof(Sgsr2PushConstants, currentTexture) == 64 &&
                  offsetof(Sgsr2PushConstants, outputTexture) == 92 &&
                  offsetof(Sgsr2PushConstants, exposure) == 96 &&
                  offsetof(Sgsr2PushConstants, hasHistory) == 108,
              "must match PushConstants in shaders/sgsr2.slang");

// DebugLine in debug_draw.slang: 28 bytes, one line of a DebugDraw.
struct GpuDebugLine
{
    math::Vec3 from{0.0f}; // world space, meters
    math::Vec3 to{0.0f};
    u32 color = 0; // sRGB: red in the lowest byte, then green and blue
};
static_assert(sizeof(GpuDebugLine) == 28, "must match DebugLine in shaders/debug_draw.slang");
static_assert(offsetof(GpuDebugLine, to) == 12 && offsetof(GpuDebugLine, color) == 24,
              "must match DebugLine in shaders/debug_draw.slang");

// PushConstants in debug_draw.slang: 16 bytes.
struct DebugDrawPushConstants
{
    u64 frame = 0; // Device::bufferAddress of this frame's FrameConstants
    u64 lines = 0; // of this frame's GpuDebugLine array
};
static_assert(sizeof(DebugDrawPushConstants) == 16, "must match PushConstants in shaders/debug_draw.slang");

} // namespace kay::render
