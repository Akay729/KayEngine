// SPDX-License-Identifier: MIT
// What is under a point of the image (render::PickingPass), for the programs where one chooses things with the
// pointer. The meshes are drawn once more into an image of a single pixel, seen through a projection as narrow
// as that pixel: the number of who is there, and its depth. Then csRead copies both where the CPU reads them.
// Vertices, instances and materials are read through buffer addresses, as in shaders/gbuffer.slang.

import common.bindless;
import common.gbuffer;
import common.mesh;

// Scalar layout, 104 bytes: clipFromWorld at 0, instances at 64, vertices at 72, materials at 80, instance at
// 88, material at 92, number at 96, transparent at 100. Mirrored by PickingPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    float4x4 clipFromWorld; // the camera's view and projection, narrowed to the pixel
    Instance* instances;    // this frame's instances
    Vertex* vertices;       // the mesh's vertex buffer
    Material* materials;    // GpuAssets' material table
    uint instance;          // into instances
    uint material;          // into materials
    uint number;            // RenderInstance::id, plus 1: 0 is for no one
    uint transparent;       // 1: the material is transparent, and only what cannot be seen at all is left out
};

// Scalar layout, 16 bytes: result at 0, numbers at 8, depth at 12. Mirrored by PickingReadPushConstants.
struct ReadPushConstants
{
    float2* result; // the number, and the depth
    uint numbers;   // Device::textureIndex of the two images
    uint depth;
};

[[vk::push_constant]]
ConstantBuffer<PushConstants> pushConstants;
[[vk::push_constant]]
ConstantBuffer<ReadPushConstants> readPushConstants;

static const float kInvisibleAlpha = 1.0 / 255.0;

struct VertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0; // for the alpha
};

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    let instance = pushConstants.instances[pushConstants.instance];
    let world = mul(instance.worldFromObject, float4(vertex.position, 1.0));
    VertexOutput output;
    output.position = mul(pushConstants.clipFromWorld, world);
    output.uv = vertex.uv;
    return output;
}

// A float holds every number up to 2^24 as it is.
[shader("fragment")]
float psMain(VertexOutput input) : SV_Target0
{
    return float(pushConstants.number);
}

// Materials with an alpha mask, or transparent.
[shader("fragment")]
float psMasked(VertexOutput input) : SV_Target0
{
    let material = pushConstants.materials[pushConstants.material];
    var alpha = material.baseColorFactor.a;
    if (material.baseColorTexture != kNoTexture)
    {
        alpha *= sampleTexture(material.baseColorTexture, kSamplerLinearRepeat, input.uv).a;
    }
    if (alpha < (pushConstants.transparent != 0 ? kInvisibleAlpha : material.alphaCutoff))
    {
        discard;
    }
    return float(pushConstants.number);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csRead()
{
    *readPushConstants.result = float2(gTextures[readPushConstants.numbers].Load(int3(0, 0, 0)).r,
                                       gTextures[readPushConstants.depth].Load(int3(0, 0, 0)).r);
}
