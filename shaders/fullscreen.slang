// SPDX-License-Identifier: MIT
// Fullscreen triangle. In M0 this is only the toolchain check: the build compiles it with slangc and
// validates it with spirv-val, then the sandbox and the tests load the SPIR-V. In M1/M2 it becomes the
// fullscreen pass used for tonemapping.
//
// Conventions for every KayEngine shader (compiler flags in cmake/KayShaders.cmake):
// - Matrices are column-major in memory: write mul(M, v) to transform the column vector v.
// - Entry point names are kept in SPIR-V (-fvk-use-entrypoint-name): pipelines refer to "vsMain" and
//   "psMain" by name.
// - Buffers and push constants use the scalar block layout (-fvk-use-scalar-layout); push constants stay
//   within 128 bytes.

import common.math;

// Scalar layout: color at offset 0, time at 16, padding at 20, 32 bytes in total. The C++ mirror must match
// it byte for byte: float[4], float, uint32_t[3].
struct PushConstants
{
    float4 color; // sRGB-encoded
    float time;   // seconds
    uint3 padding;
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Draw 3 vertices with no vertex buffer and culling disabled. Vertex ids 0, 1, 2 become uv (0, 0), (2, 0),
// (0, 2): one triangle over clip space (-1, -1), (3, -1), (-1, 3) that covers the viewport, with uv in [0, 1]
// on screen and (0, 0) at the top-left corner when the viewport height is positive.
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    VertexOutput output;
    output.uv = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    output.position = float4(output.uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// M0 placeholder: the push-constant color with a gentle left-to-right gradient that slowly breathes (4 s
// period). Shading math is linear, so the color is decoded first; an *_SRGB render target encodes the result
// again on write.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    let baseColor = srgbToLinear(pushConstants.color.rgb);
    let gradient = lerp(0.8, 1.0, input.uv.x);
    let breathing = 0.95 + 0.05 * sin(pushConstants.time * 0.5 * kPi);
    return float4(baseColor * gradient * breathing, pushConstants.color.a);
}
