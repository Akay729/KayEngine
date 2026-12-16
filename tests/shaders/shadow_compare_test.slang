// SPDX-License-Identifier: MIT
// Shader of the comparison sampler test (tests/rhi/DrawTests.cpp): a full-screen triangle that compares a depth
// with a depth texture through the shadow sampler (compareDepth), and writes the fraction that passes in red.

import common.bindless;

// Scalar layout, 16 bytes: texture at 0, depth at 4, offset at 8. Mirrored by CompareConstants in DrawTests.cpp.
struct PushConstants
{
    uint texture;  // Device::textureIndex of the depth texture, as large as the target
    float depth;   // the depth compared with its texels
    float2 offset; // added to the texture coordinates of the pixel's center, which is a texel's center
};

[[vk::push_constant]]
PushConstants pushConstants;

// One triangle over the whole target (as in shaders/tonemap.slang): draw 3 vertices.
[shader("vertex")]
float4 vsFullscreen(uint vertexId : SV_VertexID) : SV_Position
{
    let uv = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

[shader("fragment")]
float4 psCompare(float4 position : SV_Position) : SV_Target0
{
    uint width;
    uint height;
    gTextures[pushConstants.texture].GetDimensions(width, height);
    let uv = position.xy / float2(width, height) + pushConstants.offset;
    return float4(compareDepth(pushConstants.texture, uv, pushConstants.depth), 0.0, 0.0, 1.0);
}
