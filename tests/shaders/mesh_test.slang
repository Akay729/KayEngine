// SPDX-License-Identifier: MIT
// Shader of the cube test in tests/rhi/DrawTests.cpp: a textured mesh, as the sandbox drew the cube from M2 to
// M4.2, with vertices read through the vertex buffer's GPU address, the albedo from the bindless set and a
// fixed light that only tells the faces apart. Since M4.3 the engine draws meshes with shaders/gbuffer.slang.

import common.bindless;

// kay::assets::MeshVertex: 48 bytes, scalar layout.
struct Vertex
{
    float3 position;
    float3 normal;
    float2 uv;
    float4 tangent; // xyz along u, w the handedness; not used here, without normal maps
};

// Scalar layout, 80 bytes: clipFromObject at 0, vertices at 64, albedoTexture at 72, padding at 76. The C++
// mirror (MeshConstants in DrawTests.cpp) must match it byte for byte.
struct PushConstants
{
    float4x4 clipFromObject; // projection * view * model
    Vertex* vertices;        // Device::bufferAddress of the vertex buffer
    uint albedoTexture;      // Device::textureIndex of an sRGB texture
    uint padding;
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

// No vertex input: the vertex index picks the vertex out of the buffer (ARCHITECTURE.md §4).
[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    VertexOutput output;
    output.position = mul(pushConstants.clipFromObject, float4(vertex.position, 1.0));
    output.normal = vertex.normal;
    output.uv = vertex.uv;
    return output;
}

// Towards the light, in object space: from above, in front and to the right, so the three faces a camera
// usually sees have three different brightnesses.
static const float3 kLightDirection = float3(0.3, 0.8, 0.5);
static const float kAmbient = 0.25;

[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    // The texture is sRGB: the GPU returns linear values, and the sRGB target encodes the result again.
    let albedo = sampleTexture(pushConstants.albedoTexture, kSamplerLinearRepeat, input.uv).rgb;
    let diffuse = max(dot(normalize(input.normal), normalize(kLightDirection)), 0.0);
    return float4(albedo * (kAmbient + (1.0 - kAmbient) * diffuse), 1.0);
}
