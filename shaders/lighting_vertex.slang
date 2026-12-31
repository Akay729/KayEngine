// SPDX-License-Identifier: MIT
// The vertex shaders of the pass "Lighting" (shaders/lighting.slang), in a module of their own: the fragment
// shaders compare values among the pixels that the GPU computes together, and not every GPU lets the vertex
// shaders of the same module exist then (rhi::GraphicsPipelineDesc::vertexShader).

// Draw 3 vertices with no vertex buffer and culling disabled: one triangle that covers the viewport (the
// same as shaders/tonemap.slang). The fragment shaders read the targets by pixel.
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

// Between kNotEdgeDepth and kEdgeDepth of lighting.slang.
static const float kEdgeTestDepth = 0.5;

// The same triangle for psMainEdges: with the test Less against the mask of the edges, only the edges let the
// fragment shader run.
[shader("vertex")]
float4 vsMainEdges(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, kEdgeTestDepth, 1.0);
}
