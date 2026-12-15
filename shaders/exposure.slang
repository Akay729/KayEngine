// SPDX-License-Identifier: MIT
// The automatic exposure (render::ExposurePass): two compute shaders, one after the other. csHistogram counts
// the pixels of hdr by luminance, one in four; csAdapt takes the average of the counts, without the darkest and
// the brightest pixels, and moves the exposure in use toward what that average asks for, as the eye does. The
// result stays in a buffer on the GPU: the pass "Tonemap" reads it there in the same frame, and the next frame
// starts from it.

import common.bindless;
import common.exposure;

// The histogram: bin 0 holds the pixels darker than kMinEv100, among them the black ones, and each of the
// others covers kEvPerBin, up to 17.5 EV; the last one holds the brighter pixels too. The range is the one of
// render::ExposureSettings (kMinEv100, kMaxEv100).
static const uint kBinCount = 256;
static const float kMinEv100 = -8.0;
static const float kEvPerBin = 0.1;

// Scalar layout, 1040 bytes. Mirrored by GpuExposure in engine/render/src/GpuTypes.h. The counts are zero when
// the pass begins: csAdapt leaves them so.
struct Exposure
{
    uint histogram[kBinCount];
    ExposureState state;
};

// Scalar layout, 56 bytes: exposure at 0, readback at 8, hdr at 16, size at 20, minEv100 at 28, maxEv100 at
// 32, lowPercentile at 36, highPercentile at 40, toLight at 44, toDark at 48, reset at 52. Mirrored by
// ExposurePushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    Exposure* exposure;
    ExposureState* readback; // this frame's copy of the state, for the CPU
    uint hdr;                // Device::textureIndex of the image to measure
    uint2 size;              // of the image, in pixels
    float minEv100;          // the exposure the image asks for is kept between these two
    float maxEv100;
    float lowPercentile;  // the part of the counted pixels, from the darkest, that the average leaves out
    float highPercentile; // and the part after which it stops
    float toLight;        // the part of the way still to go after this frame, when the image gets brighter
    float toDark;         // the same when it gets darker
    uint reset;           // 1: no frame before this one, the exposure is the one the image asks for
};

[[vk::push_constant]]
PushConstants pushConstants;

// The distance between the pixels counted, on both axes: one in four gives the same average as all of them in
// a third of the time.
static const uint kPixelStep = 2;
// One group of 16 × 16 threads counts its pixels in its own memory first, then adds its bins to the buffer: the
// pixels of a tile look alike, so most of its bins are empty, and the buffer gets far fewer atomic additions
// than pixels. Adding them one by one takes three times as long.
static const uint kGroupSize = 16;
groupshared uint tBins[kBinCount];

uint binOf(float3 color)
{
    let ev100 = ev100FromLuminance(luminanceOf(color));
    // NaN, which a broken material could give, fails the comparison too.
    if (!(ev100 >= kMinEv100))
    {
        return 0;
    }
    return 1 + uint(min((ev100 - kMinEv100) / kEvPerBin, float(kBinCount - 2)));
}

[shader("compute")]
[numthreads(kGroupSize, kGroupSize, 1)]
void csHistogram(uint3 thread : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
    // As many threads as bins: each one clears its bin, counts its pixel, then adds its bin to the buffer.
    tBins[index] = 0;
    GroupMemoryBarrierWithGroupSync();
    let pixel = thread.xy * kPixelStep;
    if (all(pixel < pushConstants.size))
    {
        let color = gTextures[pushConstants.hdr].Load(int3(int2(pixel), 0)).rgb;
        InterlockedAdd(tBins[binOf(color)], 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (tBins[index] != 0)
    {
        InterlockedAdd(pushConstants.exposure->histogram[index], tBins[index]);
    }
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csAdapt()
{
    let exposure = pushConstants.exposure;
    uint black = exposure->histogram[0];
    uint counted = 0;
    for (uint bin = 1; bin < kBinCount; ++bin)
    {
        counted += exposure->histogram[bin];
    }

    // The average EV100 of the pixels between the two percentiles: the logarithm of the geometric average of
    // their luminances. A bin cut by a percentile counts for the part inside.
    let first = float(counted) * pushConstants.lowPercentile;
    let last = float(counted) * pushConstants.highPercentile;
    float seen = 0.0;
    float weight = 0.0;
    float sum = 0.0;
    for (uint bin = 1; bin < kBinCount; ++bin)
    {
        let next = seen + float(exposure->histogram[bin]);
        let inside = max(min(next, last) - max(seen, first), 0.0);
        weight += inside;
        sum += inside * (kMinEv100 + (float(bin) - 0.5) * kEvPerBin);
        seen = next;
    }
    ExposureState state;
    // An image all black asks for the longest exposure allowed.
    state.meteredEv100 = clamp(weight > 0.0 ? sum / weight : pushConstants.minEv100, pushConstants.minEv100,
                               pushConstants.maxEv100);
    state.ev100 = state.meteredEv100;
    if (pushConstants.reset == 0)
    {
        let previous = exposure->state.ev100;
        let left = state.meteredEv100 > previous ? pushConstants.toLight : pushConstants.toDark;
        state.ev100 = lerp(state.meteredEv100, previous, left);
    }
    state.exposure = exposureFromEv100(state.ev100);
    state.pixelCount = black + counted;
    exposure->state = state;
    *pushConstants.readback = state;

    // Ready for the next frame.
    for (uint bin = 0; bin < kBinCount; ++bin)
    {
        exposure->histogram[bin] = 0;
    }
}
