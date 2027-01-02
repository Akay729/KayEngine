// SPDX-License-Identifier: MIT
// The pass "Tonemap" of render::Renderer (render::TonemapPass): it brings hdr, or the image of the G-buffer
// view, onto the output (the backbuffer, or the image that the passes "FXAA" and "SmaaEdges" read). When the 3D
// image is smaller it stretches it (psMain); when it is larger it averages the texels under each pixel
// (psReduce), which is supersampling: SSAA. On the way it applies the exposure and the tonemapping curve, and
// dithers the result; last, it lays the image of the debug drawing over it, when there is one.
//
// Conventions for every KayEngine shader (compiler flags in cmake/KayShaders.cmake):
// - Matrices are column-major in memory: write mul(M, v) to transform the column vector v.
// - Entry point names are kept in SPIR-V (-fvk-use-entrypoint-name): pipelines refer to "vsMain", "psMain"
//   and "psReduce" by name.
// - Buffers and push constants use the scalar block layout (-fvk-use-scalar-layout); push constants stay
//   within 128 bytes.

import common.bindless;
import common.exposure;
import common.tonemap;

// Scalar layout, 68 bytes: automaticExposure at 0, sourceTexture at 8, exposure at 12, tonemapper at 16,
// dithering at 20, overlayTexture at 24, sharpness at 28, storeLuma at 32, sourceSize at 36, outputSize at 44,
// sourcePart at 52, overlayPart at 60.
// Mirrored by TonemapPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    // Its `exposure` multiplies the image: render::ExposurePass's, or one that holds a 1. Never null: llvmpipe
    // reads through a pointer even behind a test that says not to.
    ExposureState* automaticExposure;
    uint sourceTexture;               // Device::textureIndex of the image to show
    float exposure;                   // multiplies the image too
    uint tonemapper;                  // kTonemapper*
    uint dithering;                   // 1: on
    // Device::textureIndex of the image of the pass "DebugDraw", whose colors are already those of the screen,
    // or kNoTexture.
    uint overlayTexture;
    float sharpness; // render::TonemapParams::sharpness: 0 for none
    uint storeLuma;  // 1: the alpha gets the luma of the color, for the filters that look for edges
    float2 sourceSize; // in pixels
    float2 outputSize;
    float2 sourcePart; // of the textures that hold them, what the images take (samplePart)
    float2 overlayPart;
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    // The same for the whole image: read once per vertex, not once per pixel.
    nointerpolation float exposure : EXPOSURE;
};

// Draw 3 vertices with no vertex buffer and culling disabled. Vertex ids 0, 1, 2 become the clip-space corners
// (-1, -1), (3, -1), (-1, 3): one triangle that covers the viewport. The engine's viewport has Y up
// (ARCHITECTURE.md §4), so the corner (-1, -1) is the bottom-left one: uv runs from (0, 0) at the top-left of
// the target to (1, 1) at the bottom-right, like the rows of a texture.
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    VertexOutput output;
    output.position = float4(corner * 2.0 - 1.0, 0.0, 1.0);
    output.uv = float2(corner.x, 1.0 - corner.y);
    output.exposure = pushConstants.exposure * pushConstants.automaticExposure->exposure;
    return output;
}

// The image to show, stretched with a bilinear filter.
float3 sampleSource(float2 uv)
{
    return samplePart(pushConstants.sourceTexture, uv, pushConstants.sourcePart).rgb;
}

// Sharpens the image the TAA has blended (render::TonemapParams::sharpness): the color moves away from the
// average of its four neighbors, one texel of the source away or one pixel of the output, the larger of the two,
// but not beyond the darkest and the brightest of the five, which would draw halos along the edges.
float3 sharpen(float3 center, float2 uv)
{
    let texel = 1.0 / min(pushConstants.sourceSize, pushConstants.outputSize);
    let north = sampleSource(uv - float2(0.0, texel.y));
    let south = sampleSource(uv + float2(0.0, texel.y));
    let west = sampleSource(uv - float2(texel.x, 0.0));
    let east = sampleSource(uv + float2(texel.x, 0.0));
    let lowest = min(center, min(min(north, south), min(west, east)));
    let highest = max(center, max(max(north, south), max(west, east)));
    let neighbors = 0.25 * (north + south + west + east);
    return clamp(center + pushConstants.sharpness * (center - neighbors), lowest, highest);
}

// The filter of Mitchell and Netravali ("Reconstruction Filters in Computer Graphics", 1988) with B = C = 1/3,
// `x` pixels of the output away from its middle: 0 from 2 on, and a little below 0 from about 1.1 to 2, which
// keeps the edges sharp.
float mitchell(float x)
{
    let d = abs(x);
    if (d < 1.0)
    {
        return ((7.0 * d - 12.0) * d * d + 16.0 / 3.0) / 6.0;
    }
    return d < 2.0 ? (((-7.0 / 3.0 * d + 12.0) * d - 20.0) * d + 32.0 / 3.0) / 6.0 : 0.0;
}

// The texels of a larger image that lie under a pixel of the output, averaged. Each one also counts the less the
// brighter it is on the screen, as in the TAA and in the resolve of the MSAA: otherwise a lamp would win over all
// the others, and its edge would stay jagged after the tonemapping.
// - Two texels for each pixel, on both sides: the 4 texels of the pixel, all the same.
// - Otherwise Mitchell-Netravali, as wide as the pixels of the output: up to 8 x 8 texels.
float3 reduce(float2 uv, float exposure)
{
    let ratio = max(pushConstants.sourceSize / pushConstants.outputSize, float2(1.0));
    // Not ratio == 2: a division is not exact on every GPU.
    let box = all(pushConstants.sourceSize == 2.0 * pushConstants.outputSize);
    let center = uv * pushConstants.sourceSize; // texel i goes from i to i + 1
    let radius = box ? float2(1.0) : 2.0 * ratio;
    let first = int2(ceil(center - radius - 0.5));
    let last = int2(floor(center + radius - 0.5));
    let lastTexel = int2(pushConstants.sourceSize) - 1;
    var sum = float3(0.0);
    var total = 0.0;
    // Of the texels that count the most, those less than a pixel away.
    var lowest = float3(1e30);
    var highest = float3(0.0);
    for (int y = first.y; y <= last.y; ++y)
    {
        let distanceY = (float(y) + 0.5 - center.y) / ratio.y;
        let weightY = box ? 1.0 : mitchell(distanceY);
        for (int x = first.x; x <= last.x; ++x)
        {
            let distanceX = (float(x) + 0.5 - center.x) / ratio.x;
            let weight = weightY * (box ? 1.0 : mitchell(distanceX));
            let texel = clamp(int2(x, y), int2(0), lastTexel);
            let color = gTextures[pushConstants.sourceTexture].Load(int3(texel, 0)).rgb;
            let weighted = weight / (1.0 + luminanceOf(color) * exposure);
            sum += color * weighted;
            total += weighted;
            if (abs(distanceX) < 1.0 && abs(distanceY) < 1.0)
            {
                lowest = min(lowest, color);
                highest = max(highest, color);
            }
        }
    }
    // The weights below 0 would draw halos around what is much brighter than the rest, and dark texels around a
    // lamp can even bring the total below 0.
    return clamp(sum / max(total, 1e-6), lowest, highest);
}

// From a color of the source to what the output gets. The result is linear; an *_SRGB backbuffer encodes it on
// write.
float4 finish(float3 linearColor, VertexOutput input)
{
    var source = linearColor;
    if (pushConstants.sharpness > 0.0)
    {
        source = sharpen(source, input.uv);
    }
    var color = applyTonemapper(pushConstants.tonemapper, source * input.exposure);
    if (pushConstants.dithering != 0)
    {
        color = ditherSrgb8(color, ditherNoise(input.position.xy));
    }
    // The lines of the debug drawing, over everything: their image is black and transparent where there is
    // none, so its colors are already multiplied by their alpha, stretched too.
    if (pushConstants.overlayTexture != kNoTexture)
    {
        let overlay = samplePart(pushConstants.overlayTexture, input.uv, pushConstants.overlayPart);
        color = color * (1.0 - overlay.a) + overlay.rgb;
    }
    // The root is close to the curve of sRGB: equal steps of luma look about equally large.
    let luma = sqrt(saturate(dot(color, float3(0.2126, 0.7152, 0.0722))));
    return float4(color, pushConstants.storeLuma != 0 ? luma : 1.0);
}

// The bilinear filter stretches the image; at the same size every pixel lands on a texel center and gets that
// texel unchanged.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    return finish(sampleSource(input.uv), input);
}

// The image is larger than the output.
[shader("fragment")]
float4 psReduce(VertexOutput input) : SV_Target0
{
    return finish(reduce(input.uv, input.exposure), input);
}
