// SPDX-License-Identifier: MIT
// A full-screen triangle that copies a texture onto the target, stretching it when the sizes differ, for the
// tests that draw and sample (tests/rhi/DrawTests.cpp).

import common.bindless;

// Scalar layout, 4 bytes. Mirrored by the constants of the tests.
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

// Draw 3 vertices with no vertex buffer and culling disabled: one triangle that covers the viewport, with uv
// from (0, 0) at the top-left of the target to (1, 1) at the bottom-right (the same as shaders/tonemap.slang).
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    VertexOutput output;
    output.position = float4(corner * 2.0 - 1.0, 0.0, 1.0);
    output.uv = float2(corner.x, 1.0 - corner.y);
    return output;
}

// Bilinear copy: at the same size every pixel lands on a texel center and gets that texel unchanged.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    let color = sampleTexture(pushConstants.sourceTexture, kSamplerLinearClamp, input.uv);
    return float4(color.rgb, 1.0);
}
