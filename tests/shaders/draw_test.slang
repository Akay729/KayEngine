// SPDX-License-Identifier: MIT
// Shaders of the drawing tests (tests/rhi/DrawTests.cpp): a rectangle of one color at one depth, and a compute
// shader that fills a storage texture with one color.

import common.bindless;

// Scalar layout, 48 bytes: color at 0, rect at 16, depth at 32, storageTexture at 36, padding at 40. Mirrored
// by RectConstants in DrawTests.cpp.
struct PushConstants
{
    float4 color;        // written as is
    float4 rect;         // x0, y0, x1, y1 in normalized device coordinates, Y up
    float depth;         // 1 near, 0 far (reversed Z)
    uint storageTexture; // Device::textureIndex, for csFill
    uint2 padding;
};

[[vk::push_constant]]
PushConstants pushConstants;

// Six vertices: two counter-clockwise triangles over the rectangle. Corner 0 is (x0, y0), 1 is (x1, y0), 2 is
// (x1, y1) and 3 is (x0, y1); the triangles are 0-1-2 and 0-2-3.
[shader("vertex")]
float4 vsRect(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = (vertexId < 3u) ? vertexId : (vertexId == 3u ? 0u : vertexId - 2u);
    let rect = pushConstants.rect;
    let x = (corner == 1u || corner == 2u) ? rect.z : rect.x;
    let y = (corner >= 2u) ? rect.w : rect.y;
    return float4(x, y, pushConstants.depth, 1.0);
}

[shader("fragment")]
float4 psRect() : SV_Target0
{
    return pushConstants.color;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 id : SV_DispatchThreadID)
{
    uint width;
    uint height;
    gStorageTexturesRgba16f[NonUniformResourceIndex(pushConstants.storageTexture)].GetDimensions(width, height);
    if (id.x < width && id.y < height)
    {
        gStorageTexturesRgba16f[NonUniformResourceIndex(pushConstants.storageTexture)][id.xy] = pushConstants.color;
    }
}
