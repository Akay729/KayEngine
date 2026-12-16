// SPDX-License-Identifier: MIT
// The pass "DebugDraw" of render::Renderer (render::DebugDrawPass): the lines of a render::DebugDraw, one pixel
// wide, drawn into an image of their own that the pass "Tonemap" lays over the final image. The depth of the
// scene hides what is behind its surfaces.

import common.frame;
import common.math;

// Scalar layout, 28 bytes: from at 0, to at 12, color at 24. Mirrored by GpuDebugLine in
// engine/render/src/GpuTypes.h.
struct DebugLine
{
    float3 from; // world space, meters
    float3 to;
    uint color; // sRGB: red in the lowest byte, then green and blue
};

// Scalar layout, 16 bytes: frame at 0, lines at 8. Mirrored by DebugDrawPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // this frame's constants: the camera
    DebugLine* lines;      // this frame's lines
};

[[vk::push_constant]]
PushConstants pushConstants;

// Brings the lines this much nearer to the camera, as a part of their distance, so that those that lie on a
// surface, such as the edges of a box around a wall, are not half hidden by it: 2 cm at 10 meters.
static const float kTowardCamera = 0.002;

struct VertexOutput
{
    float4 position : SV_Position;
    nointerpolation float3 color : COLOR0; // linear
};

// A list of lines without a vertex buffer: two vertices for each line.
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let line = pushConstants.lines[vertexId / 2];
    let position = vertexId % 2 == 0 ? line.from : line.to;
    VertexOutput output;
    // Without the jitter: the lines stay still while the TAA moves the image under them.
    output.position = mul(pushConstants.frame->unjitteredClipFromWorld, float4(position, 1.0));
    // With reversed Z the depth is nearPlane / distance: a larger one is nearer.
    output.position.z *= 1.0 + kTowardCamera;
    let color = float3(line.color & 0xFF, (line.color >> 8) & 0xFF, (line.color >> 16) & 0xFF) / 255.0;
    output.color = srgbToLinear(color);
    return output;
}

// The alpha says where there is a line: the image starts empty, with an alpha of 0.
[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    return float4(input.color, 1.0);
}
