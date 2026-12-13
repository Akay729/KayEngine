// SPDX-License-Identifier: MIT
// Shaders of the render graph tests (tests/render/RenderGraphGpuTests.cpp): a compute shader that fills a
// storage texture with one color, a full-screen copy of a sampled texture, and a rectangle of one color.

import common.bindless;

// Scalar layout, 40 bytes: color at 0, rect at 16, texture at 32, padding at 36. Mirrored by GraphConstants in
// RenderGraphGpuTests.cpp.
struct PushConstants
{
    float4 color; // csFill and psRect, written as is
    float4 rect;  // vsRect: x0, y0, x1, y1 in normalized device coordinates, Y up
    uint texture; // Device::textureIndex: the storage texture of csFill, the sampled texture of psCopy
    uint padding;
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 id : SV_DispatchThreadID)
{
    uint width;
    uint height;
    gStorageTexturesRgba16f[pushConstants.texture].GetDimensions(width, height);
    if (id.x < width && id.y < height)
    {
        gStorageTexturesRgba16f[pushConstants.texture][id.xy] = pushConstants.color;
    }
}

// One triangle over the whole target (as in shaders/fullscreen.slang): draw 3 vertices.
[shader("vertex")]
float4 vsFullscreen(uint vertexId : SV_VertexID) : SV_Position
{
    let uv = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// Copies the texel under each pixel: the source has the size of the target.
[shader("fragment")]
float4 psCopy(float4 position : SV_Position) : SV_Target0
{
    return gTextures[pushConstants.texture].Load(int3(int2(position.xy), 0));
}

// Six vertices: two counter-clockwise triangles over the rectangle (as in draw_test.slang).
[shader("vertex")]
float4 vsRect(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = (vertexId < 3u) ? vertexId : (vertexId == 3u ? 0u : vertexId - 2u);
    let rect = pushConstants.rect;
    let x = (corner == 1u || corner == 2u) ? rect.z : rect.x;
    let y = (corner >= 2u) ? rect.w : rect.y;
    return float4(x, y, 0.5, 1.0);
}

[shader("fragment")]
float4 psRect() : SV_Target0
{
    return pushConstants.color;
}
