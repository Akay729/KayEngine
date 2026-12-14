// SPDX-License-Identifier: MIT
// Fullscreen triangle and the pass "Output" of render::Renderer: it copies the 3D image, drawn at the
// resolution of the settings, onto the output (the backbuffer), stretching it when it is smaller. In M5.4
// psMain becomes the tonemapping.
//
// Conventions for every KayEngine shader (compiler flags in cmake/KayShaders.cmake):
// - Matrices are column-major in memory: write mul(M, v) to transform the column vector v.
// - Entry point names are kept in SPIR-V (-fvk-use-entrypoint-name): pipelines refer to "vsMain" and
//   "psMain" by name.
// - Buffers and push constants use the scalar block layout (-fvk-use-scalar-layout); push constants stay
//   within 128 bytes.

import common.bindless;

// Scalar layout, 4 bytes. Mirrored by OutputPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    uint sourceTexture; // Device::textureIndex of the image to copy
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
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
    return output;
}

// Bilinear copy: at the same size every pixel lands on a texel center and gets that texel unchanged. The
// values are linear; an *_SRGB backbuffer encodes them on write.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    let color = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, input.uv);
    return float4(color.rgb, 1.0);
}
