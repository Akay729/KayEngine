// SPDX-License-Identifier: MIT
// The pass "TAA" of render::Renderer (render::TaaPass): the temporal antialiasing. Every frame the projection
// moves by a fraction of a pixel (the jitter, render::jitterOffset), so the pixels of successive frames see
// different points of their area. This pass blends the current frame, hdr, with the history, the image it
// wrote in the frame before, read where each pixel's surface was then (the velocity of the pass "GBuffer").
// What it writes is both the image the frame shows and the history of the next frame. After Karis, "High
// Quality Temporal Supersampling" (SIGGRAPH 2014), and Salvi, "An Excursion in Temporal Supersampling" (GDC
// 2016).

import common.bindless;
import common.exposure;
import common.frame;

// Scalar layout, 32 bytes: frame at 0, currentTexture at 8, historyTexture at 12, velocityTexture at 16,
// depthTexture at 20, exposure at 24, currentWeight at 28. Mirrored by TaaPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // FrameConstantsBuffer::write: the size of the image
    uint currentTexture;  // Device::textureIndex of hdr
    uint historyTexture;  // of the image this pass wrote in the frame before, the same size
    uint velocityTexture; // of the velocity of the pass "GBuffer"
    uint depthTexture;    // of the depth of the G-buffer
    // About the exposure of the frame before: it says how bright a color is on the screen, for compress.
    float exposure;
    // How much the current frame counts: 1 without a history, then less and less down to about 0.1.
    float currentWeight;
};

[[vk::push_constant]]
PushConstants pushConstants;

// The same full-screen triangle as shaders/tonemap.slang.
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

// Colors are compared and blended after a curve that keeps them below 1 (Karis 2014), which weighs each by
// the inverse of its brightness on the screen: a lamp that covers a pixel in one frame out of eight does not
// outshine the other seven. expand undoes compress.
float3 compress(float3 color, float exposure)
{
    return color / (1.0 + luminanceOf(color) * exposure);
}

float3 expand(float3 color, float exposure)
{
    return color / max(1.0 - luminanceOf(color) * exposure, 1e-4);
}

// YCoCg separates the brightness from the color: the box of the neighbors is tighter there than in RGB.
float3 rgbToYCoCg(float3 color)
{
    return float3(dot(color, float3(0.25, 0.5, 0.25)), dot(color, float3(0.5, 0.0, -0.5)),
                  dot(color, float3(-0.25, 0.5, -0.25)));
}

float3 yCoCgToRgb(float3 color)
{
    return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
}

// One bilinear read of mip level 0.
float3 sampleLevelZero(uint texture, float2 uv)
{
    return gTextures[NonUniformResourceIndex(texture)].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0).rgb;
}

// The history at `uv` through a Catmull-Rom filter, which keeps it sharp where a bilinear one would blur it a
// little more at every frame: 5 bilinear reads, without the four corners of the 4 x 4 texels, whose weights are
// small. Never negative.
float3 sampleCatmullRom(uint texture, float2 uv, float2 size)
{
    let position = uv * size;
    let center = floor(position - 0.5) + 0.5;
    let f = position - center;
    let w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    let w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    let w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    let w3 = f * f * (-0.5 + 0.5 * f);
    let w12 = w1 + w2;
    let texel = 1.0 / size;
    let uv0 = (center - 1.0) * texel;
    let uv3 = (center + 2.0) * texel;
    let uv12 = (center + w2 / w12) * texel;
    var result = sampleLevelZero(texture, float2(uv12.x, uv0.y)) * (w12.x * w0.y);
    result += sampleLevelZero(texture, float2(uv0.x, uv12.y)) * (w0.x * w12.y);
    result += sampleLevelZero(texture, uv12) * (w12.x * w12.y);
    result += sampleLevelZero(texture, float2(uv3.x, uv12.y)) * (w3.x * w12.y);
    result += sampleLevelZero(texture, float2(uv12.x, uv3.y)) * (w12.x * w3.y);
    let weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(result / weight, 0.0);
}

// Moves `color` toward the center of the box until it is inside (Playdead, "Temporal Reprojection
// Anti-Aliasing in INSIDE", GDC 2016): the history keeps its direction from the center, and loses only what
// the current neighbors cannot explain.
float3 clipToBox(float3 color, float3 boxMin, float3 boxMax)
{
    let center = 0.5 * (boxMax + boxMin);
    let extent = 0.5 * (boxMax - boxMin) + 1e-6;
    let offset = color - center;
    let units = abs(offset / extent);
    let largest = max(units.x, max(units.y, units.z));
    return largest > 1.0 ? center + offset / largest : color;
}

// How far from the mean of the neighbors, in standard deviations, the history may stay (Salvi 2016).
static const float kVarianceClip = 1.0;

[shader("fragment")]
float4 psMain(float4 position : SV_Position) : SV_Target0
{
    let texel = int2(position.xy);
    let size = int2(pushConstants.frame->sceneSize);
    let exposure = pushConstants.exposure;

    // The 3 x 3 pixels of the current frame around: their mean and spread bound the history, and the nearest
    // surface among them gives the velocity (Karis 2014), so the edges of moving objects follow them.
    var center = float3(0.0);
    var sum = float3(0.0);
    var sumOfSquares = float3(0.0);
    var nearestDepth = -1.0; // reversed Z: the largest is the nearest
    var nearest = texel;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            let at = clamp(texel + int2(x, y), int2(0), size - 1);
            let color =
                rgbToYCoCg(compress(gTextures[pushConstants.currentTexture].Load(int3(at, 0)).rgb, exposure));
            if (x == 0 && y == 0)
            {
                center = color;
            }
            sum += color;
            sumOfSquares += color * color;
            let depth = gTextures[pushConstants.depthTexture].Load(int3(at, 0)).r;
            if (depth > nearestDepth)
            {
                nearestDepth = depth;
                nearest = at;
            }
        }
    }
    if (pushConstants.currentWeight >= 1.0)
    {
        return float4(expand(yCoCgToRgb(center), exposure), 1.0); // no history yet
    }

    // Where the surface was in the frame before. Outside the image, or behind the camera then (a velocity of
    // 2), there is no history.
    let velocity = gTextures[pushConstants.velocityTexture].Load(int3(nearest, 0)).xy;
    let previousUv = (float2(texel) + 0.5) / float2(size) - velocity;
    if (any(previousUv < 0.0) || any(previousUv > 1.0))
    {
        return float4(expand(yCoCgToRgb(center), exposure), 1.0);
    }
    let history =
        rgbToYCoCg(compress(sampleCatmullRom(pushConstants.historyTexture, previousUv, float2(size)), exposure));
    let mean = sum / 9.0;
    let deviation = sqrt(max(sumOfSquares / 9.0 - mean * mean, 0.0));
    let clipped = clipToBox(history, mean - kVarianceClip * deviation, mean + kVarianceClip * deviation);
    let blended = lerp(clipped, center, pushConstants.currentWeight);
    return float4(expand(yCoCgToRgb(blended), exposure), 1.0);
}
