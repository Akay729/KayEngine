// SPDX-License-Identifier: MIT
// Dear ImGui, drawn by kay::render::ImGuiRenderer: the vertices ImGui writes every frame, read through the
// buffer's GPU address, textured from the bindless set and blended with straight alpha over the target.

import common.bindless;
import common.math;

// ImDrawVert as ImGui lays it out: 20 bytes, scalar layout. The color packs R in the lowest byte, then G, B
// and A, sRGB-encoded.
struct Vertex
{
    float2 position; // in ImGui's coordinates: pixels of the window, from the top-left corner, Y down
    float2 uv;
    uint color;
};

// Scalar layout, 32 bytes: scale at 0, translate at 8, vertices at 16, texture at 24, padding at 28. Mirrored
// by ImGuiPushConstants in engine/render/src/ImGuiRenderer.cpp.
struct PushConstants
{
    // Normalized device coordinates = position * scale + translate. With Y up in normalized coordinates
    // (ARCHITECTURE.md §4), scale.y is negative.
    float2 scale;
    float2 translate;
    Vertex* vertices; // the first vertex of the draw: VtxOffset is already in the address
    uint texture;     // Device::textureIndex of the texture the draw samples
    uint padding;
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float4 color : COLOR0; // linear
    float2 uv : TEXCOORD0;
};

// Indexed draws with a vertex offset of 0: the index is the vertex.
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    let color = float4(vertex.color & 0xFF, (vertex.color >> 8) & 0xFF, (vertex.color >> 16) & 0xFF,
                       vertex.color >> 24) / 255.0;
    VertexOutput output;
    output.position = float4(vertex.position * pushConstants.scale + pushConstants.translate, 0.0, 1.0);
    // ImGui's colors are sRGB; the target is sRGB too, and blending happens in linear space between the two
    // conversions. Alpha is not a color: it stays as it is.
    output.color = float4(srgbToLinear(color.rgb), color.a);
    output.uv = vertex.uv;
    return output;
}

[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    // ImGui's textures are sRGB: the GPU returns linear values. The atlas of the fonts is white, with the
    // coverage of the glyphs in alpha.
    return input.color * sampleTexture(pushConstants.texture, kSamplerLinearClamp, input.uv);
}
