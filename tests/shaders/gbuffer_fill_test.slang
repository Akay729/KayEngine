// SPDX-License-Identifier: MIT
// Fills the G-buffer of tests/render/LightingTests.cpp with one value per target, as if the G-buffer pass had
// drawn a wall that covers the whole image at one depth: a full-screen triangle at that depth.

import common.gbuffer;

// Scalar layout, 56 bytes. Mirrored by FillConstants in tests/render/LightingTests.cpp.
struct PushConstants
{
    float4 albedo;   // 0: linear base color, and the occlusion of the map
    float3 normal;   // 16: world space, unit
    float depth;     // 28: reversed Z; 0 is the far plane, where nothing is drawn
    float2 material; // 32: roughness, metallic
    float4 hdr;      // 40: emitted light
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, pushConstants.depth, 1.0);
}

struct GBufferOutput
{
    float4 albedo : SV_Target0;
    float2 normal : SV_Target1;
    float4 material : SV_Target2;
    float4 hdr : SV_Target3;
};

[shader("fragment")]
GBufferOutput psMain()
{
    GBufferOutput output;
    output.albedo = pushConstants.albedo;
    output.normal = octahedralEncode(pushConstants.normal);
    output.material = float4(pushConstants.material, 0.0, 0.0);
    output.hdr = pushConstants.hdr;
    return output;
}
