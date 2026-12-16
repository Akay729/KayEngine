// SPDX-License-Identifier: MIT
// The shadow pass (render::ShadowPass): draws the depth of the meshes of render::GpuAssets, seen from the
// light that casts the shadow, into the shadow map. Only depth: the opaque materials have no fragment shader,
// those with an alpha mask discard by it (psMasked). Vertices, instances and materials are read through
// buffer addresses, as in shaders/gbuffer.slang.

import common.bindless;
import common.gbuffer;
import common.mesh;

// Scalar layout, 96 bytes: shadowFromWorld at 0, instances at 64, vertices at 72, materials at 80, instance at
// 88, material at 92. Mirrored by ShadowPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    float4x4 shadowFromWorld; // the light's view and projection: reversed Z, far plane at infinity
    Instance* instances;      // this frame's instances
    Vertex* vertices;         // the mesh's vertex buffer
    Material* materials;      // GpuAssets' material table
    uint instance;            // into instances
    uint material;            // into materials
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0; // for the alpha mask
};

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    let instance = pushConstants.instances[pushConstants.instance];
    let world = mul(instance.worldFromObject, float4(vertex.position, 1.0));
    VertexOutput output;
    output.position = mul(pushConstants.shadowFromWorld, world);
    output.uv = vertex.uv;
    return output;
}

// Materials with AlphaMode::Mask: where the G-buffer pass discards, the light passes through.
[shader("fragment")]
void psMasked(VertexOutput input)
{
    let material = pushConstants.materials[pushConstants.material];
    var alpha = material.baseColorFactor.a;
    if (material.baseColorTexture != kNoTexture)
    {
        alpha *= sampleTexture(material.baseColorTexture, kSamplerLinearRepeat, input.uv).a;
    }
    if (alpha < material.alphaCutoff)
    {
        discard;
    }
}
