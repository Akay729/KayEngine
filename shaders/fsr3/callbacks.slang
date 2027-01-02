// SPDX-License-Identifier: MIT
// What the shaders of AMD FidelityFX Super Resolution 3.1 (shaders/thirdparty/fsr3/, untouched) read and write:
// our version of AMD's ffx_fsr3upscaler_callbacks_hlsl.h, with the bindless textures of common/bindless.slang in
// place of registers, and the constants behind a pointer. Every pass of render::Fsr3Upscaler includes this file,
// then AMD's common header, then the headers with its functions, whose names and types are AMD's.
//
// The differences from AMD's file, beyond where things come from:
// - the velocity of what stands still comes from the depth, as in the pass "TAA" (LoadInputMotionVector);
// - in the first frame of a history (FrameIndex() == 0) what belongs to the frame before reads as zero, so
//   nothing has to be cleared when the history starts over;
// - each mip level of the pyramid is a texture of its own;
// - the output is the history itself: without AMD's sharpening they hold the same colors, and the sharpening of
//   the pass "Tonemap" does its work.

import common.bindless;

#define FFX_GPU 1
#define FFX_HLSL 1
#define FFX_HLSL_SM 66
#define FFX_HALF 0
#define FFX_SPD_NO_WAVE_OPERATIONS 1 // the same result without quad operations, which not every GPU has here
#define FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS 1
#define FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT 1
#define FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH 1
#define FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS 0
#define FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING 0
#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2  // computed, not read from a table
#define FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 2 // the same
// Two names that AMD's headers compare without having defined them.
#define FFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF 0
#define __XBATG_EXTRA_16_BIT_OPTIMISATION 0
// Says to AMD's common header that SceneAverageLuma has its FrameInfo.
#define FSR3UPSCALER_BIND_SRV_FRAME_INFO 1

#include "ffx_core.h"

// The storage textures of the formats below, in the binding of gStorageTexturesRgba16f. Here and not in
// bindless.slang: only these passes write them.
[[vk::binding(2, 0)]]
[[vk::image_format("r8")]]
RWTexture2D<float> gStorageR8[];
[[vk::binding(2, 0)]]
[[vk::image_format("r16f")]]
RWTexture2D<float> gStorageR16f[];
[[vk::binding(2, 0)]]
[[vk::image_format("r32f")]]
RWTexture2D<float> gStorageR32f[];
[[vk::binding(2, 0)]]
[[vk::image_format("rg16f")]]
RWTexture2D<float2> gStorageRg16f[];
// The levels of the pyramid. The last: each group of the shader writes a texel of it, and the last group reads them all.
[[vk::binding(2, 0)]]
[[vk::image_format("rg16f")]]
globallycoherent RWTexture2D<float2> gStorageRg16fCoherent[];
[[vk::binding(2, 0)]]
[[vk::image_format("rgba8")]]
RWTexture2D<float4> gStorageRgba8[];
[[vk::binding(2, 0)]]
[[vk::image_format("r32ui")]]
globallycoherent RWTexture2D<uint> gStorageR32ui[];

static const uint kMipLevels = 6;

// Scalar layout, 212 bytes: the offsets are in the comments. Mirrored by Fsr3Constants in
// engine/render/src/GpuTypes.h. The first 148 bytes are those of AMD's Fsr3UpscalerConstants.
struct Fsr3Constants
{
    int2 renderSize;              // 0: the 3D image, in pixels
    int2 previousRenderSize;      // 8
    int2 upscaleSize;             // 16: the output
    int2 previousUpscaleSize;     // 24
    int2 maxRenderSize;           // 32: the textures that hold the 3D image, renderSize or more
    int2 maxUpscaleSize;          // 40
    float4 deviceToViewDepth;     // 48: a depth d is at y / (d - x) meters; z and w, the tangents of half the view
    float2 jitter;                // 64: how far the projection moved the image, in pixels of it
    float2 previousJitter;        // 72
    float2 motionVectorScale;     // 80: unused: the velocity is already in parts of the image
    float2 downscaleFactor;       // 88: renderSize / upscaleSize
    float2 jitterCancellation;    // 96: unused: the velocity has no jitter
    float tanHalfFov;             // 104
    float jitterSequenceLength;   // 108
    float deltaTime;              // 112: seconds
    float deltaPreExposure;       // 116: 1: the colors are not exposed
    float viewSpaceToMeters;      // 120: 1
    float frameIndex;             // 124: of the history: 0 when it starts over
    float velocityFactor;         // 128
    float reactivenessScale;      // 132
    float shadingChangeScale;     // 136
    float accumulationAddedPerFrame;   // 140
    float minDisocclusionAccumulation; // 144
    float exposure;               // 148: from the colors of the image to those of the screen
    // The downsampling of the pyramid (AMD FidelityFX SPD).
    uint mipCount;                // 152
    uint workGroupCount;          // 156
    // As in the pass "TAA" (shaders/taa.slang): from this frame's clip space to where the history has it.
    float4 historyFromClip[3];    // 160
    uint cameraMoved;             // 208
};

// The same for every pass: each sets the textures that it uses. Scalar layout, 124 bytes: constants at 0, then
// the indices, 4 bytes each, in this order. Mirrored by Fsr3PushConstants in engine/render/src/GpuTypes.h.
struct Fsr3PushConstants
{
    Fsr3Constants* constants;
    uint color;             // hdr of this frame
    uint depth;             // of the G-buffer
    uint velocity;          // of the G-buffer
    uint reactive;          // how much of each pixel the transparent surfaces cover, or kNoTexture
    uint dilatedVelocity;   // rg16f: of the nearest surface around each pixel
    uint dilatedDepth;      // r32f: of the same surface
    uint reconstructedDepth; // r32ui: where the surfaces of this frame were in the frame before
    uint farthestDepth;     // r16f
    uint farthestDepthHalf; // r16f, half the size
    uint luma;              // r16f: of this frame
    uint previousLuma;      // r16f
    uint lumaHistory;       // rgba16f: of the last four frames
    uint previousLumaHistory; // rgba16f
    uint accumulation;      // r8: how long each surface has been in the history
    uint previousAccumulation; // r8
    uint shadingChange;     // r8, half the size
    uint newLocks;          // r8, as large as the output
    uint reactiveMasks;     // rgba8
    uint lumaInstability;   // r16f
    uint frameInfo;         // rgba16f, 1 x 1
    uint counter;           // r32ui, 1 x 1
    uint output;            // rgba16f: the image of the frame, and the history of the next one
    uint history;           // rgba16f: the image of the frame before
    uint pyramid[kMipLevels]; // rg16f: from half the size of the image down
};

[[vk::push_constant]]
Fsr3PushConstants pushConstants;

#define kay_constants pushConstants.constants

FfxInt32x2 RenderSize() { return kay_constants->renderSize; }
FfxInt32x2 PreviousFrameRenderSize() { return kay_constants->previousRenderSize; }
FfxInt32x2 MaxRenderSize() { return kay_constants->maxRenderSize; }
FfxInt32x2 UpscaleSize() { return kay_constants->upscaleSize; }
FfxInt32x2 PreviousFrameUpscaleSize() { return kay_constants->previousUpscaleSize; }
FfxInt32x2 MaxUpscaleSize() { return kay_constants->maxUpscaleSize; }
FfxFloat32x2 Jitter() { return kay_constants->jitter; }
FfxFloat32x2 PreviousFrameJitter() { return kay_constants->previousJitter; }
FfxFloat32x4 DeviceToViewSpaceTransformFactors() { return kay_constants->deviceToViewDepth; }
FfxFloat32x2 MotionVectorScale() { return kay_constants->motionVectorScale; }
FfxFloat32x2 DownscaleFactor() { return kay_constants->downscaleFactor; }
FfxFloat32x2 MotionVectorJitterCancellation() { return kay_constants->jitterCancellation; }
FfxFloat32 TanHalfFoV() { return kay_constants->tanHalfFov; }
FfxFloat32 JitterSequenceLength() { return kay_constants->jitterSequenceLength; }
FfxFloat32 DeltaTime() { return kay_constants->deltaTime; }
FfxFloat32 DeltaPreExposure() { return kay_constants->deltaPreExposure; }
FfxFloat32 ViewSpaceToMetersFactor() { return kay_constants->viewSpaceToMeters; }
FfxFloat32 FrameIndex() { return kay_constants->frameIndex; }
FfxFloat32 VelocityFactor() { return kay_constants->velocityFactor; }
FfxFloat32 AccumulationAddedPerFrame() { return kay_constants->accumulationAddedPerFrame; }
FfxFloat32 MinDisocclusionAccumulation() { return kay_constants->minDisocclusionAccumulation; }
FfxFloat32 Exposure() { return kay_constants->exposure; }
FfxUInt32 MipCount() { return kay_constants->mipCount; }
FfxUInt32 NumWorkGroups() { return kay_constants->workGroupCount; }
FfxUInt32x2 WorkGroupOffset() { return FfxUInt32x2(0, 0); }

// Whether there is a frame before this one.
bool hasHistory() { return kay_constants->frameIndex > 0.0; }

// Texel `texel` and one bilinear read of texture `index`.
float4 loadTexel(uint index, int2 texel) { return gTextures[index].Load(int3(texel, 0)); }
float4 sampleAt(uint index, float2 uv)
{
    return gTextures[index].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0);
}
// Whether `texel` is in the 3D image: outside, the texture has nothing, or what is there is undefined.
bool isInImage(uint2 texel) { return all(texel < uint2(RenderSize())); }

// --- What the renderer gives ---

FfxFloat32x3 LoadInputColor(FfxUInt32x2 iPxPos) { return loadTexel(pushConstants.color, iPxPos).rgb; }
FfxFloat32x3 SampleInputColor(FfxFloat32x2 fUV) { return sampleAt(pushConstants.color, fUV).rgb; }
FfxFloat32 LoadInputDepth(FfxUInt32x2 iPxPos) { return loadTexel(pushConstants.depth, iPxPos).r; }
FfxFloat32 SampleInputDepth(FfxFloat32x2 fUV) { return sampleAt(pushConstants.depth, fUV).r; }

// As in shaders/taa.slang: the velocity of what stands still, which the pass "GBuffer" leaves to the depth, and
// the one that says that there is no history.
static const float kVelocityFromDepth = -4.0;
static const float kNoHistoryVelocity = 2.0;

// From where the surface at `iPxPos` is to where it was, in parts of the image: our velocity goes the other way.
FfxFloat32x2 LoadInputMotionVector(FfxUInt32x2 iPxPos)
{
    let velocity = loadTexel(pushConstants.velocity, iPxPos).xy;
    if (velocity.x != kVelocityFromDepth)
    {
        return -velocity;
    }
    if (kay_constants->cameraMoved == 0)
    {
        return float2(0.0);
    }
    let uv = (float2(iPxPos) + 0.5) / float2(RenderSize());
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, LoadInputDepth(iPxPos), 1.0);
    let rows = kay_constants->historyFromClip;
    let w = dot(rows[2], clip);
    if (w <= 1e-6)
    {
        return float2(-kNoHistoryVelocity); // behind the camera of the frame before
    }
    return float2(dot(rows[0], clip), dot(rows[1], clip)) / w - uv;
}

FfxFloat32 LoadReactiveMask(FfxUInt32x2 iPxPos)
{
    if (pushConstants.reactive == kNoTexture)
    {
        return 0.0;
    }
    return loadTexel(pushConstants.reactive, iPxPos).r * kay_constants->reactivenessScale;
}

// AMD's second mask, for what has neither a velocity nor a depth and does not cover what is behind, such as a
// reflection that moves: no pass of ours draws it.
FfxInt32x2 GetTransparencyAndCompositionMaskResourceDimensions() { return MaxRenderSize(); }
FfxFloat32 SampleTransparencyAndCompositionMask(FfxFloat32x2 fUV) { return 0.0; }

// --- What a pass writes for the next ones ---

void StoreDilatedMotionVector(FfxUInt32x2 iPxPos, FfxFloat32x2 fMotionVector)
{
    gStorageRg16f[pushConstants.dilatedVelocity][iPxPos] = fMotionVector;
}
FfxFloat32x2 LoadDilatedMotionVector(FfxUInt32x2 iPxPos)
{
    return isInImage(iPxPos) ? loadTexel(pushConstants.dilatedVelocity, iPxPos).xy : float2(0.0);
}
FfxFloat32x2 SampleDilatedMotionVector(FfxFloat32x2 fUV)
{
    return sampleAt(pushConstants.dilatedVelocity, fUV).xy;
}

void StoreDilatedDepth(FfxUInt32x2 iPxPos, FfxFloat32 fDepth)
{
    gStorageR32f[pushConstants.dilatedDepth][iPxPos] = fDepth;
}
FfxFloat32 LoadDilatedDepth(FfxUInt32x2 iPxPos)
{
    return isInImage(iPxPos) ? loadTexel(pushConstants.dilatedDepth, iPxPos).r : 0.0;
}
FfxFloat32 SampleDilatedDepth(FfxFloat32x2 fUV) { return sampleAt(pushConstants.dilatedDepth, fUV).r; }

// The nearest surface that fell on each pixel of the frame before: with reversed Z, the largest depth. The bits of
// positive numbers are in the order of the numbers.
void StoreReconstructedDepth(FfxUInt32x2 iPxPos, FfxFloat32 fDepth)
{
    InterlockedMax(gStorageR32ui[pushConstants.reconstructedDepth][iPxPos], asuint(fDepth));
}
FfxFloat32 LoadReconstructedPrevDepth(FfxUInt32x2 iPxPos)
{
    return asfloat(gStorageR32ui[pushConstants.reconstructedDepth][iPxPos]);
}

void StoreFarthestDepth(FfxUInt32x2 iPxPos, FfxFloat32 fDepth)
{
    gStorageR16f[pushConstants.farthestDepth][iPxPos] = fDepth;
}
FfxFloat32 LoadFarthestDepth(FfxUInt32x2 iPxPos) { return loadTexel(pushConstants.farthestDepth, iPxPos).r; }

FfxInt32x2 GetFarthestDepthMip1ResourceDimensions() { return MaxRenderSize() / 2; }
void StoreFarthestDepthMip1(FfxUInt32x2 iPxPos, FfxFloat32 fDepth)
{
    if (all(iPxPos < uint2(MaxRenderSize() / 2)))
    {
        gStorageR16f[pushConstants.farthestDepthHalf][iPxPos] = fDepth;
    }
}
FfxFloat32 SampleFarthestDepthMip1(FfxFloat32x2 fUV)
{
    return sampleAt(pushConstants.farthestDepthHalf, fUV).r;
}

void StoreCurrentLuma(FfxUInt32x2 iPxPos, FfxFloat32 fLuma)
{
    gStorageR16f[pushConstants.luma][iPxPos] = fLuma;
}
FfxFloat32 LoadCurrentLuma(FfxUInt32x2 iPxPos) { return loadTexel(pushConstants.luma, iPxPos).r; }
FfxFloat32 SampleCurrentLuma(FfxFloat32x2 uv) { return sampleAt(pushConstants.luma, uv).r; }
FfxFloat32 LoadPreviousLuma(FfxUInt32x2 iPxPos)
{
    return hasHistory() ? loadTexel(pushConstants.previousLuma, iPxPos).r : 0.0;
}

void StoreLumaHistory(FfxUInt32x2 iPxPos, FfxFloat32x4 fLumaHistory)
{
    gStorageTexturesRgba16f[pushConstants.lumaHistory][iPxPos] = fLumaHistory;
}
FfxFloat32x4 SampleLumaHistory(FfxFloat32x2 fUV)
{
    return hasHistory() ? sampleAt(pushConstants.previousLumaHistory, fUV) : float4(0.0);
}

void StoreLumaInstability(FfxUInt32x2 iPxPos, FfxFloat32 fLumaInstability)
{
    gStorageR16f[pushConstants.lumaInstability][iPxPos] = fLumaInstability;
}
FfxFloat32 SampleLumaInstability(FfxFloat32x2 uv) { return sampleAt(pushConstants.lumaInstability, uv).r; }

void StoreAccumulation(FfxUInt32x2 iPxPos, FfxFloat32 fAccumulation)
{
    gStorageR8[pushConstants.accumulation][iPxPos] = fAccumulation;
}
FfxFloat32 SampleAccumulation(FfxFloat32x2 fUV)
{
    return hasHistory() ? sampleAt(pushConstants.previousAccumulation, fUV).r : 0.0;
}

void StoreShadingChange(FfxUInt32x2 iPxPos, FfxFloat32 fShadingChange)
{
    gStorageR8[pushConstants.shadingChange][iPxPos] = fShadingChange;
}
FfxFloat32 SampleShadingChange(FfxFloat32x2 fUV)
{
    return sampleAt(pushConstants.shadingChange, fUV).r * kay_constants->shadingChangeScale;
}

void StoreDilatedReactiveMasks(FfxUInt32x2 iPxPos, FfxFloat32x4 fDilatedReactiveMasks)
{
    gStorageRgba8[pushConstants.reactiveMasks][iPxPos] = fDilatedReactiveMasks;
}
FfxFloat32x4 SampleDilatedReactiveMasks(FfxFloat32x2 fUV) { return sampleAt(pushConstants.reactiveMasks, fUV); }

void StoreNewLocks(FfxUInt32x2 iPxPos, FfxFloat32 newLock)
{
    if (all(iPxPos < uint2(UpscaleSize())))
    {
        gStorageR8[pushConstants.newLocks][iPxPos] = newLock;
    }
}
FfxFloat32 LoadRwNewLocks(FfxUInt32x2 iPxPos) { return gStorageR8[pushConstants.newLocks][iPxPos]; }

// --- The pyramid ---

// The size of a mip level of the pyramid: of the texture, or of the part of it that this frame fills.
int2 pyramidSize(int2 imageSize, uint level) { return max((imageSize / 2) >> level, int2(1)); }

FfxInt32x2 GetSPDMipDimensions(FfxUInt32 uMipLevel) { return pyramidSize(MaxRenderSize(), uMipLevel); }
// AMD's texture is cleared at every frame, because the filter can reach what the frame did not write; here the
// coordinates stop at what it wrote.
FfxFloat32x2 SampleSPDMipLevel(FfxFloat32x2 fUV, FfxUInt32 mipLevel)
{
    let size = float2(pyramidSize(MaxRenderSize(), mipLevel));
    let used = float2(pyramidSize(RenderSize(), mipLevel));
    return sampleAt(pushConstants.pyramid[mipLevel], min(fUV, (used - 0.5) / size)).xy;
}
FfxFloat32x2 RWLoadPyramid(FfxInt32x2 iPxPos, FfxUInt32 index)
{
    return gStorageRg16fCoherent[pushConstants.pyramid[index]][iPxPos];
}
void StorePyramid(FfxInt32x2 iPxPos, FfxFloat32x2 outValue, FfxUInt32 index)
{
    if (index < kMipLevels && all(iPxPos < GetSPDMipDimensions(index)))
    {
        gStorageRg16fCoherent[pushConstants.pyramid[index]][iPxPos] = outValue;
    }
}
void SPD_IncreaseAtomicCounter(inout FfxUInt32 spdCounter)
{
    InterlockedAdd(gStorageR32ui[pushConstants.counter][uint2(0, 0)], 1, spdCounter);
}
void SPD_ResetAtomicCounter() { gStorageR32ui[pushConstants.counter][uint2(0, 0)] = 0; }

// AMD keeps an exposure of its own in here, smoothed over the frames: ours comes from the pass "Exposure", and only
// the mean luminance of the frame is read.
FfxFloat32x4 LoadFrameInfo() { return float4(0.0); }
void StoreFrameInfo(FfxFloat32x4 fInfo)
{
    gStorageTexturesRgba16f[pushConstants.frameInfo][uint2(0, 0)] = fInfo;
}
FfxFloat32x4 FrameInfo() { return loadTexel(pushConstants.frameInfo, int2(0, 0)); }

// --- The output ---

FfxFloat32x4 LoadHistory(FfxUInt32x2 iPxHistory) { return loadTexel(pushConstants.history, iPxHistory); }
FfxFloat32x4 SampleHistory(FfxFloat32x2 fUV) { return sampleAt(pushConstants.history, fUV); }
void StoreInternalColorAndWeight(FfxUInt32x2 iPxPos, FfxFloat32x4 fColorAndWeight)
{
    gStorageTexturesRgba16f[pushConstants.output][iPxPos] = fColorAndWeight;
}
void StoreUpscaledOutput(FfxUInt32x2 iPxPos, FfxFloat32x3 fColor) {} // the history has the same colors

// AMD's table of Lanczos weights, which the computed ones replace.
FfxFloat32 SampleLanczos2Weight(FfxFloat32 x) { return 0.0; }
