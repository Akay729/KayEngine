// SPDX-License-Identifier: MIT
// The pass "FXAA" of render::Renderer (render::FxaaPass): it smooths the jagged edges of the finished image,
// after the tonemapping, looking only at the image. It follows the algorithm of FXAA 3.11 by Timothy Lottes
// (NVIDIA, 2011), the one its "quality" version describes:
// 1. a pixel whose neighbors have about its luma is not on an edge, and stays as it is;
// 2. the edge runs along the rows or along the columns, and crosses the image between the pixel and the
//    neighbor that differs more;
// 3. the pass follows it both ways until the luma changes: those are the ends of a step of the staircase;
// 4. the nearer the closer end, the more the color comes from the other side of the edge: the staircase
//    becomes a ramp. The bilinear filter mixes the two colors, sampled between them;
// 5. a pixel unlike all of its neighbors, such as a thin line, moves toward them too.
// Last, it lays the image of the debug drawing over the result, when there is one: its lines stay sharp.

import common.bindless;

// Scalar layout, 40 bytes: overlayTexture at 4, texelSize at 8, edgeThreshold at 16, minEdgeThreshold at 20,
// subpixel at 24, quality at 28, overlayPart at 32. Mirrored by FxaaPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    // Device::textureIndex of the image: an *_SRGB texture with the luma of each color in the alpha, as the
    // pass "Tonemap" writes it (render::TonemapParams::storeLuma).
    uint sourceTexture;
    uint overlayTexture;    // as in tonemap.slang, or kNoTexture
    float2 texelSize;       // 1 / the size of the source
    float edgeThreshold;    // how much the luma must change to be an edge, as a fraction of the brightest
    float minEdgeThreshold; // and at least this: the eye does not see the edges in the dark
    float subpixel;         // how much a pixel unlike its neighbors moves toward them, from 0 to 1
    uint quality;           // an index in kStepCounts and kSteps
    float2 overlayPart;     // as in tonemap.slang
};

[[vk::push_constant]]
PushConstants pushConstants;

// How far the search along the edge goes at each step, in pixels: first one at a time, then longer, between
// two texels, where the bilinear filter gives their average. The last ones jump over the rest of a long edge.
static const uint kMaxSteps = 12;
static const uint kStepCounts[3] = { 5, 8, 12 };
static const float kSteps[3][kMaxSteps] = {
    { 1.0, 1.5, 2.0, 4.0, 12.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 },
    { 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0, 0.0, 0.0, 0.0, 0.0 },
    { 1.0, 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0 },
};

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// One triangle that covers the viewport, as in tonemap.slang.
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    VertexOutput output;
    output.position = float4(corner * 2.0 - 1.0, 0.0, 1.0);
    output.uv = float2(corner.x, 1.0 - corner.y);
    return output;
}

// The color, and the luma in the alpha.
float4 sampleSource(float2 uv)
{
    return gTextures[pushConstants.sourceTexture].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0);
}

// The luma of the 2 x 2 texels around a corner of theirs: x is the one at the bottom left, then y, z and w
// counterclockwise.
float4 gatherLuma(float2 uv)
{
    return gTextures[pushConstants.sourceTexture].GatherAlpha(gSamplers[kSamplerLinearClamp], uv);
}

// The color where the pixel of `uv`, on an edge or not, must take it from.
float3 antialias(float2 uv)
{
    let texel = pushConstants.texelSize;
    let source = sampleSource(uv);
    let center = source.a;
    let topLeft = gatherLuma(uv - 0.5 * texel);
    let bottomRight = gatherLuma(uv + 0.5 * texel);
    let north = topLeft.z;
    let west = topLeft.x;
    let east = bottomRight.z;
    let south = bottomRight.x;
    let lowest = min(center, min(min(north, south), min(west, east)));
    let highest = max(center, max(max(north, south), max(west, east)));
    let range = highest - lowest;
    if (range < max(pushConstants.minEdgeThreshold, highest * pushConstants.edgeThreshold))
    {
        return source.rgb;
    }

    let northWest = topLeft.w;
    let southEast = bottomRight.y;
    let northEast = sampleSource(uv + float2(texel.x, -texel.y)).a;
    let southWest = sampleSource(uv + float2(-texel.x, texel.y)).a;

    // A pixel unlike its neighbors: how far its luma is from their average, compared with the whole range.
    let average = (2.0 * (north + south + west + east) + northWest + northEast + southWest + southEast) / 12.0;
    let unlike = smoothstep(0.0, 1.0, saturate(abs(average - center) / range));
    let subpixelShift = unlike * unlike * pushConstants.subpixel;

    // Along the rows the luma changes little if the edge is horizontal.
    let changeDown = abs(northWest + southWest - 2.0 * west) + 2.0 * abs(north + south - 2.0 * center) +
                     abs(northEast + southEast - 2.0 * east);
    let changeAcross = abs(northWest + northEast - 2.0 * north) + 2.0 * abs(west + east - 2.0 * center) +
                       abs(southWest + southEast - 2.0 * south);
    let isHorizontal = changeDown >= changeAcross;

    // The side where the edge is.
    let before = isHorizontal ? north : west;
    let after = isHorizontal ? south : east;
    let isBefore = abs(before - center) >= abs(after - center);
    let gradient = max(abs(before - center), abs(after - center));
    let side = isBefore ? -1.0 : 1.0;
    let toOtherSide = side * (isHorizontal ? float2(0.0, texel.y) : float2(texel.x, 0.0));
    let edgeLuma = 0.5 * (center + (isBefore ? before : after));

    // Both ways along the edge, on the border between the two rows or columns of texels: the luma there is the
    // average of the two sides, until one of them changes.
    let along = isHorizontal ? float2(texel.x, 0.0) : float2(0.0, texel.y);
    let start = uv + 0.5 * toOtherSide;
    let limit = 0.25 * gradient;
    let stepCount = kStepCounts[pushConstants.quality];
    float backward = 0.0; // pixels walked
    float forward = 0.0;
    float backwardLuma = 0.0; // at the end, compared with edgeLuma
    float forwardLuma = 0.0;
    bool backwardDone = false;
    bool forwardDone = false;
    for (uint i = 0; i < stepCount && !(backwardDone && forwardDone); ++i)
    {
        let stride = kSteps[pushConstants.quality][i];
        if (!backwardDone)
        {
            backward += stride;
            backwardLuma = sampleSource(start - backward * along).a - edgeLuma;
            backwardDone = abs(backwardLuma) >= limit;
        }
        if (!forwardDone)
        {
            forward += stride;
            forwardLuma = sampleSource(start + forward * along).a - edgeLuma;
            forwardDone = abs(forwardLuma) >= limit;
        }
    }

    // The nearer end. Where the luma goes there the way of this pixel, the step belongs to the other side, and
    // this pixel keeps its color.
    let isBackwardNearer = backward < forward;
    let nearest = min(backward, forward);
    let endLuma = isBackwardNearer ? backwardLuma : forwardLuma;
    let isInStep = (endLuma < 0.0) != (center < edgeLuma);
    let edgeShift = isInStep ? 0.5 - nearest / (backward + forward) : 0.0;
    return sampleSource(uv + max(edgeShift, subpixelShift) * toOtherSide).rgb;
}

[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    var color = antialias(input.uv);
    if (pushConstants.overlayTexture != kNoTexture)
    {
        let overlay = samplePart(pushConstants.overlayTexture, input.uv, pushConstants.overlayPart);
        color = color * (1.0 - overlay.a) + overlay.rgb;
    }
    return float4(color, 1.0);
}
