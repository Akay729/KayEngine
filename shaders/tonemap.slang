// SPDX-License-Identifier: MIT
// The pass "Tonemap" of render::Renderer (render::TonemapPass): it brings hdr, or the image of the G-buffer
// view, onto the output (the backbuffer, or the image that the pass "FXAA" reads), stretching it when the 3D
// image is smaller. On the way it applies the exposure and the tonemapping curve, and dithers the result; last, it lays
// the image of the debug drawing over it, when there is one.
//
// Conventions for every KayEngine shader (compiler flags in cmake/KayShaders.cmake):
// - Matrices are column-major in memory: write mul(M, v) to transform the column vector v.
// - Entry point names are kept in SPIR-V (-fvk-use-entrypoint-name): pipelines refer to "vsMain" and
//   "psMain" by name.
// - Buffers and push constants use the scalar block layout (-fvk-use-scalar-layout); push constants stay
//   within 128 bytes.

import common.bindless;
import common.exposure;
import common.tonemap;

// Scalar layout, 36 bytes: automaticExposure at 0, sourceTexture at 8, exposure at 12, tonemapper at 16,
// dithering at 20, overlayTexture at 24, sharpness at 28, storeLuma at 32. Mirrored by TonemapPushConstants in
// engine/render/src/GpuTypes.h.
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

// Sharpens the image the TAA has blended (render::TonemapParams::sharpness): the color moves away from the
// average of its four neighbors, one texel of the source away, but not beyond the darkest and the brightest of
// the five, which would draw halos along the edges.
float3 sharpen(float3 center, float2 uv)
{
    uint width = 0;
    uint height = 0;
    gTextures[NonUniformResourceIndex(pushConstants.sourceTexture)].GetDimensions(width, height);
    let texel = 1.0 / float2(float(width), float(height));
    let north = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, uv - float2(0.0, texel.y)).rgb;
    let south = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, uv + float2(0.0, texel.y)).rgb;
    let west = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, uv - float2(texel.x, 0.0)).rgb;
    let east = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, uv + float2(texel.x, 0.0)).rgb;
    let lowest = min(center, min(min(north, south), min(west, east)));
    let highest = max(center, max(max(north, south), max(west, east)));
    let neighbors = 0.25 * (north + south + west + east);
    return clamp(center + pushConstants.sharpness * (center - neighbors), lowest, highest);
}

// The bilinear filter stretches the image; at the same size every pixel lands on a texel center and gets that
// texel unchanged. The result is linear; an *_SRGB backbuffer encodes it on write.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    var source = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, input.uv).rgb;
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
        let overlay = sampleTexture(pushConstants.overlayTexture, kSamplerLinearClamp, input.uv);
        color = color * (1.0 - overlay.a) + overlay.rgb;
    }
    // The root is close to the curve of sRGB: equal steps of luma look about equally large.
    let luma = sqrt(saturate(dot(color, float3(0.2126, 0.7152, 0.0722))));
    return float4(color, pushConstants.storeLuma != 0 ? luma : 1.0);
}
