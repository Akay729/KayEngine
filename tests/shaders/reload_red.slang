// SPDX-License-Identifier: MIT
// Shader of the shader reload tests (tests/rhi/ShaderReloadTests.cpp). reload_red.slang and
// reload_green.slang have the same entry points and push constants and differ only in the color they give,
// so a test can swap one file for the other under a pipeline and see which one the GPU runs.

// The color of this file: red (reload_green.slang has green).
static const float4 kColor = float4(1.0, 0.0, 0.0, 1.0);

// Scalar layout, 8 bytes. Mirrored by ReloadConstants in ShaderReloadTests.cpp.
struct PushConstants
{
    float4* output; // Device::bufferAddress of a buffer of at least 16 bytes, for csMain
};

[[vk::push_constant]]
PushConstants pushConstants;

// A triangle that covers the target: vertex ids 0, 1, 2 become the corners (-1, -1), (3, -1), (-1, 3).
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

[shader("fragment")]
float4 psMain() : SV_Target0
{
    return kColor;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csMain()
{
    pushConstants.output[0] = kColor;
}
