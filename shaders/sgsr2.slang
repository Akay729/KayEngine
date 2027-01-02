// Copyright (c) 2023, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause
//
// The passes "SGSR convert" and "SGSR upscale" of render::Sgsr2Upscaler: Snapdragon Game Super Resolution 2, the
// variant of two compute passes, written again in Slang from the GLSL of Qualcomm
// (https://github.com/SnapdragonStudios/snapdragon-gsr, commit d926f07, sgsr/v2/include/glsl_2_pass_cs; the
// license is in shaders/thirdparty/sgsr2/LICENSE). The first prepares the 3D image, at its size: the colors after a curve, and for each pixel how far its surface has moved and how much it stands out from what is behind. The
// second, for each pixel of the output, filters the pixels of the 3D image around it, brings the history within
// their colors and blends the two.
//
// The differences from the original:
// - the colors after the curve are in 64 bits; the original packs them in 32, which in a dark room are too few;
// - reversed Z, and our velocity, in parts of the image: what stands still gets it from the depth;
// - the velocity is that of the nearest surface of the 3 x 3 pixels around, so that the edges of what moves follow
//   it; the original takes that of the pixel where there is one;
// - the image written is the history too, with the colors of the scene and not those after the curve: one image
//   less, and the history stays right when the exposure changes;
// - the transparent surfaces take weight away from the history (UpscalerParams::reactive), as in the pass "TAA";
// - what was outside the image in the frame before has no history;
// - the curve is undone exactly: the original leaves a margin, which would darken the history at every frame;
// - the weight that the original keeps in the alpha of the history was always 0: it is not there.

import common.bindless;
import common.frame;

// Scalar layout, 112 bytes: frame at 0, historyFromClip at 8, outputSize at 56, currentTexture at 64,
// velocityTexture at 68, depthTexture at 72, reactiveTexture at 76, colorTexture at 80, motionTexture at 84,
// historyTexture at 88, outputTexture at 92, exposure at 96, tanHalfView at 100, cameraMoved at 104 and hasHistory
// at 108. Mirrored by Sgsr2PushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame;     // the size of the 3D image
    float4 historyFromClip[3]; // as in shaders/taa.slang
    uint2 outputSize;
    uint currentTexture;  // hdr of this frame
    uint velocityTexture; // of the G-buffer
    uint depthTexture;    // of the G-buffer
    uint reactiveTexture; // how much of each pixel the transparent surfaces cover, or kNoTexture
    uint colorTexture;    // rgba16f: what csConvert makes of the colors
    uint motionTexture;   // rgba16f: the velocity, how much the pixel stands out, and its brightest channel
    uint historyTexture;  // rgba16f, of the frame before
    uint outputTexture;   // rgba16f
    float exposure;       // from the colors of the image to those of the screen
    float tanHalfView;    // of half the angle that the camera sees across
    uint cameraMoved;     // 0: what stands still has no velocity, and the filter takes nine pixels, not five
    uint hasHistory;      // 0 in the first frame of a history
};

[[vk::push_constant]]
PushConstants pushConstants;

// As in shaders/taa.slang.
static const float kVelocityFromDepth = -4.0;
static const float kNoHistoryVelocity = 2.0;
static const float kReactiveWeight = 0.5;
// How much of the history that the colors around do not explain stays where nothing moves (Qualcomm's
// MinLerpContribution).
static const float kStillContribution = 0.3;

// The colors after the curve, in YCoCg: Y from 0 to 1, Co and Cg from -0.5 to 0.5.
float3 toYCoCg(float3 color)
{
    let y = 0.25 * (color.r + 2.0 * color.g + color.b);
    let co = 0.5 * (color.r - color.b);
    return float3(y, co, y + co - color.r);
}

// The same for a color of the scene.
float3 compress(float3 color)
{
    let exposed = color * pushConstants.exposure;
    return toYCoCg(exposed / (max(max(exposed.r, exposed.g), exposed.b) + 1.0));
}

// Where the surface at `texel`, at `depth`, was in the frame before, if it stands still: how far it has moved, in
// parts of the image.
float2 stillVelocity(int2 texel, float depth, float2 size)
{
    if (pushConstants.cameraMoved == 0)
    {
        return float2(0.0);
    }
    let uv = (float2(texel) + 0.5) / size;
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    let rows = pushConstants.historyFromClip;
    let w = dot(rows[2], clip);
    if (w <= 1e-6)
    {
        return float2(kNoHistoryVelocity); // behind the camera of the frame before
    }
    return uv - float2(dot(rows[0], clip), dot(rows[1], clip)) / w;
}

float depthAt(int2 texel, int2 size)
{
    return gTextures[pushConstants.depthTexture].Load(int3(clamp(texel, int2(0), size - 1), 0)).r;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csConvert(uint3 threadId : SV_DispatchThreadID)
{
    let size = int2(pushConstants.frame->sceneSize);
    let texel = int2(threadId.xy);
    if (any(texel >= size))
    {
        return;
    }
    // The 4 x 4 pixels around the corner between `texel` and the next one down to the right, in four blocks of 2 x 2:
    // the nearest surface of each, of the four pixels in the middle, and of the 3 x 3 around `texel`.
    var blocks = float4(0.0);
    var middle = 0.0;
    var nearest = -1.0; // reversed Z: the largest is the nearest
    var nearestTexel = texel;
    for (int y = -1; y <= 2; ++y)
    {
        for (int x = -1; x <= 2; ++x)
        {
            let depth = depthAt(texel + int2(x, y), size);
            let block = (y > 0 ? 2 : 0) + (x > 0 ? 1 : 0);
            blocks[block] = max(blocks[block], depth);
            if (x >= 0 && x <= 1 && y >= 0 && y <= 1)
            {
                middle = max(middle, depth);
            }
            if (x <= 1 && y <= 1 && depth > nearest)
            {
                nearest = depth;
                nearestTexel = texel + int2(x, y);
            }
        }
    }
    nearestTexel = clamp(nearestTexel, int2(0), size - 1);
    // How much the surface in the middle stands out from those around, from 0 to 1: as FSR 2 separates depths, more
    // where the camera sees a wider angle and the image has more pixels.
    var standsOut = 0.0;
    if (middle > 1.0e-5)
    {
        let separation = 1.37e-5 * pushConstants.tanHalfView * length(float2(size)) * middle;
        let near = saturate(separation / (abs(middle - blocks) + 1.19e-7));
        standsOut = saturate(1.0 - 0.25 * dot(near, float4(1.0)));
    }
    var velocity = gTextures[pushConstants.velocityTexture].Load(int3(nearestTexel, 0)).xy;
    if (velocity.x == kVelocityFromDepth)
    {
        velocity = stillVelocity(nearestTexel, nearest, float2(size));
    }
    let color = max(gTextures[pushConstants.currentTexture].Load(int3(texel, 0)).rgb, 0.0) * pushConstants.exposure;
    let brightest = max(max(color.r, color.g), color.b) + 1.0;
    gStorageTexturesRgba16f[pushConstants.colorTexture][texel] = float4(toYCoCg(color / brightest), 1.0);
    gStorageTexturesRgba16f[pushConstants.motionTexture][texel] = float4(velocity, standsOut, brightest);
}

// About a Lanczos filter, without its divisions and its sines; `squared` is the square of the distance, up to 1.
float fastLanczos(float squared)
{
    let y = squared - 1.0;
    return (0.75 * y + y * y) * y * y;
}

// The pixels that the filter reads: the five of the cross always, the corners with a still camera.
static const int2 kOffsets[9] = {int2(0, 1),  int2(1, 0),  int2(-1, 0), int2(0, 0),  int2(0, -1),
                                 int2(1, 1),  int2(-1, 1), int2(1, -1), int2(-1, -1)};

[shader("compute")]
[numthreads(8, 8, 1)]
void csUpscale(uint3 threadId : SV_DispatchThreadID)
{
    if (any(threadId.xy >= pushConstants.outputSize))
    {
        return;
    }
    let inputSize = float2(pushConstants.frame->sceneSize);
    let outputSize = float2(pushConstants.outputSize);
    let jitter = pushConstants.frame->jitter;
    let ratio = outputSize / inputSize;
    let uv = (float2(threadId.xy) + 0.5) / outputSize;
    let position = uv * inputSize; // of the pixel, in those of the 3D image
    let jittered = clamp(position + jitter, float2(0.5), inputSize - 0.5);
    let texel = int2(jittered);
    let motion = gTextures[pushConstants.motionTexture].SampleLevel(
        gSamplers[kSamplerLinearClamp], jittered / float2(pushConstants.frame->textureSize), 0.0);
    let velocity = motion.xy;
    let standsOut = motion.z;
    let reset = pushConstants.hasHistory == 0;
    // In normalized device coordinates, as the original measures it.
    let moved = length(2.0 * velocity * outputSize);

    // The color of the pixel from those around it, and the box of those colors. The filter is narrower where the image
    // is brought to more pixels, and wider where a surface stands out and in the first frame.
    let widest = min(ratio.x, 1.99);
    let fresh = reset ? 1.0 : 0.0;
    let narrow = widest - widest * fresh;
    let bias = 0.5 * lerp(narrow, max(1.0, 0.3 + 0.3 * narrow), max(0.25 * standsOut, fresh));
    let curve = lerp(-2.0, -3.0, saturate(moved * 0.02));
    let fromCenter = float2(texel) + 0.5 - jitter - position;
    var sum = float4(0.0);
    var boxMin = float3(1e9);
    var boxMax = float3(-1e9);
    var boxCenter = float3(0.0);
    var boxSquares = float3(0.0);
    var boxWeight = 0.0;
    let count = pushConstants.cameraMoved == 0 ? 9 : 5;
    for (int i = 0; i < count; ++i)
    {
        let at = clamp(texel + kOffsets[i], int2(0), int2(inputSize) - 1);
        let color = gTextures[pushConstants.colorTexture].Load(int3(at, 0)).rgb;
        let offset = fromCenter + float2(kOffsets[i]);
        let squared = dot(offset, offset);
        let weight = fastLanczos(saturate(squared * bias * bias));
        sum += float4(color * weight, weight);
        boxMin = min(boxMin, color);
        boxMax = max(boxMax, color);
        let share = exp(squared * curve);
        boxCenter += color * share;
        boxSquares += color * color * share;
        boxWeight += share;
    }
    boxCenter /= boxWeight;
    let deviation = sqrt(abs(boxSquares / boxWeight - boxCenter * boxCenter));
    let current = clamp(sum.rgb / sum.w, boxMin - 0.05, boxMax + 0.05);
    let currentWeight = sum.w / 3.0;

    var result = current;
    if (!reset)
    {
        // How much the history counts: less where it moved fast, nothing where a surface has just stood out.
        var historyWeight = 1.0 - standsOut;
        historyWeight = min(historyWeight, lerp(historyWeight, currentWeight * 10.0, saturate(10.0 * moved)));
        historyWeight = min(historyWeight, lerp(historyWeight, currentWeight, saturate(moved * 0.05)));
        let before = uv - velocity;
        if (any(before < 0.0) || any(before > 1.0))
        {
            historyWeight = 0.0; // it was outside the image
        }
        // The colors it may have: the more the image is enlarged, the further from those of this frame.
        let widening = min(20.0, pow(ratio.x * ratio.y, 3.0));
        let extent = deviation * lerp(widening, 1.0, max(standsOut, saturate(moved * 0.05)));
        boxMin = max(boxMin, boxCenter - extent);
        boxMax = min(boxMax, boxCenter + extent);
        let previous = gTextures[pushConstants.historyTexture].SampleLevel(
            gSamplers[kSamplerLinearClamp], saturate(before), 0.0).rgb;
        var history = compress(previous);
        if (any(history < boxMin) || any(history > boxMax))
        {
            // Outside them, a still pixel keeps some of it: a detail that the jitter sees in some frames only.
            let kept = abs(velocity.x) + abs(velocity.y) > 5e-7 ? 0.0 : kStillContribution;
            history = lerp(clamp(history, boxMin, boxMax), history, kept);
            historyWeight = lerp(min(historyWeight, 0.1), historyWeight, kept);
        }
        if (pushConstants.reactiveTexture != kNoTexture)
        {
            historyWeight *= 1.0 - kReactiveWeight * gTextures[pushConstants.reactiveTexture].Load(int3(texel, 0)).r;
        }
        result = lerp(history, current, saturate(currentWeight / max(historyWeight + currentWeight, 1.19e-7)));
    }

    // Back to the colors of the scene. A lamp much brighter than white would lose its light in the curve.
    let rest = result.x - result.z;
    let curved = saturate(float3(rest + result.y, result.x + result.z, rest - result.y));
    var scale = 1.0 / max(1.0 - max(max(curved.r, curved.g), curved.b), 1.0e-3);
    if (motion.w > 1000.0)
    {
        scale = motion.w;
    }
    gStorageTexturesRgba16f[pushConstants.outputTexture][threadId.xy] =
        float4(curved * scale / pushConstants.exposure, 1.0);
}
