// SPDX-License-Identifier: MIT
// The passes "SmaaEdges", "SmaaWeights" and "SMAA" of render::Renderer (render::SmaaPass): they smooth the
// jagged edges of the finished image, after the tonemapping, looking only at the image. SMAA recognizes the
// shapes of the edges, steps, corners and diagonals, and works out how much of each pixel the surface on the
// other side covers:
// 1. psEdges marks the sides, left and top, where a pixel differs from its neighbor;
// 2. psWeights follows each edge to its ends, which tell its shape, and reads from a table, areaTex, how much
//    of the pixel is on the other side;
// 3. psBlend mixes each pixel with its neighbors by those weights, and lays the image of the debug drawing
//    over the result, when there is one: its lines stay sharp.
//
// The technique is SMAA 1x by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego
// Gutierrez ("SMAA: Enhanced Subpixel Morphological Antialiasing", Eurographics 2012). The functions are
// those of its reference, SMAA.hlsl, as it is: cmake/KayDependencies.cmake downloads it. Here are only the
// names of our textures and the entry points.

import common.bindless;

// Scalar layout, 60 bytes: areaTexture at 16, overlayTexture at 32, threshold at 36, maxSearchSteps at 40,
// maxDiagonalSteps at 44, cornerRounding at 48, overlayPart at 52. Mirrored by SmaaPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    float2 texelSize; // 1 / the size of the image
    float2 size;      // in pixels
    // Device::textureIndex of the two tables of the reference, and of what the pass reads: for psEdges and
    // psBlend the image, an *_SRGB texture with the luma of each color in the alpha, as the pass "Tonemap"
    // writes it (render::TonemapParams::storeLuma); for psWeights the edges.
    uint areaTexture;
    uint searchTexture;
    uint sourceTexture;
    uint secondTexture;    // the weights, for psBlend
    uint overlayTexture;   // for psBlend, as in tonemap.slang, or kNoTexture
    float threshold;       // how much the luma must change to be an edge
    int maxSearchSteps;    // along an edge, of two pixels each
    int maxDiagonalSteps;  // along a diagonal, of one pixel; 0: no search for the diagonals
    float cornerRounding;  // 0 keeps the corners as sharp as it can, 100 rounds them as any other edge
    float2 overlayPart;    // as in tonemap.slang
};

[[vk::push_constant]]
PushConstants pushConstants;

// What SMAA.hlsl wants from who includes it. Its textures are indices of ours.
#define SMAA_CUSTOM_SL
#define SMAA_RT_METRICS float4(pushConstants.texelSize, pushConstants.size)
#define SMAA_THRESHOLD pushConstants.threshold
#define SMAA_MAX_SEARCH_STEPS pushConstants.maxSearchSteps
#define SMAA_MAX_SEARCH_STEPS_DIAG pushConstants.maxDiagonalSteps
#define SMAA_CORNER_ROUNDING pushConstants.cornerRounding
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#define SMAATexture2D(tex) uint tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) sampleLevelZero(tex, coord)
#define SMAASampleLevelZeroPoint(tex, coord) sampleLevelZero(tex, coord)
#define SMAASampleLevelZeroOffset(tex, coord, offset) sampleLevelZero(tex, (coord) + float2(offset) * pushConstants.texelSize)
#define SMAASample(tex, coord) sampleLevelZero(tex, coord)
#define SMAASampleOffset(tex, coord, offset) SMAASampleLevelZeroOffset(tex, coord, offset)
// Only the edge detection uses it, for the luma of a color.
#define SMAASamplePoint(tex, coord) sampleLuma(tex, coord)

float4 sampleLevelZero(uint textureIndex, float2 uv)
{
    return gTextures[textureIndex].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0);
}

// The luma that the pass "Tonemap" has left in the alpha, as a gray: the weights of the three channels add up
// to 1, so SMAA.hlsl finds it again.
float4 sampleLuma(uint textureIndex, float2 uv)
{
    return float4(gTextures[textureIndex].SampleLevel(gSamplers[kSamplerNearestClamp], uv, 0.0).a);
}

#include "SMAA.hlsl"

struct Triangle
{
    float4 position;
    float2 uv;
};

// One triangle that covers the viewport, as in tonemap.slang.
Triangle fullScreenTriangle(uint vertexId)
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    Triangle result;
    result.position = float4(corner * 2.0 - 1.0, 0.0, 1.0);
    result.uv = float2(corner.x, 1.0 - corner.y);
    return result;
}

struct EdgesVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 offsets[3] : TEXCOORD1;
};

[shader("vertex")]
EdgesVertex vsEdges(uint vertexId : SV_VertexID)
{
    let corner = fullScreenTriangle(vertexId);
    EdgesVertex output;
    output.position = corner.position;
    output.uv = corner.uv;
    SMAAEdgeDetectionVS(corner.uv, output.offsets);
    return output;
}

// The target starts from 0: SMAALumaEdgeDetectionPS discards the pixels without edges.
[shader("fragment")]
float2 psEdges(EdgesVertex input) : SV_Target0
{
    return SMAALumaEdgeDetectionPS(input.uv, input.offsets, pushConstants.sourceTexture);
}

struct WeightsVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float2 pixel : TEXCOORD1;
    float4 offsets[3] : TEXCOORD2;
};

[shader("vertex")]
WeightsVertex vsWeights(uint vertexId : SV_VertexID)
{
    let corner = fullScreenTriangle(vertexId);
    WeightsVertex output;
    output.position = corner.position;
    output.uv = corner.uv;
    SMAABlendingWeightCalculationVS(corner.uv, output.pixel, output.offsets);
    return output;
}

[shader("fragment")]
float4 psWeights(WeightsVertex input) : SV_Target0
{
    return SMAABlendingWeightCalculationPS(input.uv, input.pixel, input.offsets, pushConstants.sourceTexture,
                                           pushConstants.areaTexture, pushConstants.searchTexture, float4(0.0));
}

struct BlendVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 offset : TEXCOORD1;
};

[shader("vertex")]
BlendVertex vsBlend(uint vertexId : SV_VertexID)
{
    let corner = fullScreenTriangle(vertexId);
    BlendVertex output;
    output.position = corner.position;
    output.uv = corner.uv;
    SMAANeighborhoodBlendingVS(corner.uv, output.offset);
    return output;
}

[shader("fragment")]
float4 psBlend(BlendVertex input) : SV_Target0
{
    var color =
        SMAANeighborhoodBlendingPS(input.uv, input.offset, pushConstants.sourceTexture, pushConstants.secondTexture)
            .rgb;
    if (pushConstants.overlayTexture != kNoTexture)
    {
        let overlay = samplePart(pushConstants.overlayTexture, input.uv, pushConstants.overlayPart);
        color = color * (1.0 - overlay.a) + overlay.rgb;
    }
    return float4(color, 1.0);
}
