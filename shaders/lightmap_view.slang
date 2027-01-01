// SPDX-License-Identifier: MIT
// The view of the lightmaps' layout (render::LightmapViewPass): the opaque meshes, each texel of their
// lightmap a square of a checkerboard. The program shows the image in place of the final one, to check how
// large the texels are, whether they are stretched and where the pieces of a layout end. Vertices, instances
// and materials are read through buffer addresses, as in shaders/gbuffer.slang.

import common.bindless;
import common.gbuffer;
import common.math;
import common.mesh;

// Scalar layout, 120 bytes: clipFromWorld at 0, instances at 64, vertices at 72, lightmapUvs at 80, materials
// at 88, instance at 96, material at 100, lightmapSize at 104, number at 112, unused at 116. Mirrored by
// LightmapViewPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    float4x4 clipFromWorld;
    Instance* instances; // this frame's instances
    Vertex* vertices;    // the mesh's vertex buffer
    uint* lightmapUvs;   // for each vertex, u in the low 16 bits and v in the high ones; only with a layout
    Material* materials; // GpuAssets' material table
    uint instance;       // into instances
    uint material;       // into materials
    uint2 lightmapSize;  // in texels; 0: the mesh has no layout
    uint number;         // RenderInstance::id
    uint unused;
};

[[vk::push_constant]]
ConstantBuffer<PushConstants> pushConstants;

// Flat, darker than any tint: a surface without a layout.
static const float3 kNoLayoutColor = float3(0.35, 0.0, 0.0);
// How bright the two squares of the checkerboard are.
static const float kDarkSquare = 0.4;
static const float kLightSquare = 1.0;
// The hues of the tints, from orange to purple: red is for what has no layout.
static const float kFirstHue = 0.08;
static const float kLastHue = 0.88;
// Where the light of the shading comes from, and how dark the faces turned away are.
static const float3 kLightDirection = normalize(float3(0.35, 0.8, 0.5));
static const float kDarkestShade = 0.6;

struct VertexOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;    // for the alpha
    float2 texel : TEXCOORD1; // in the lightmap
};

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    let instance = pushConstants.instances[pushConstants.instance];
    VertexOutput output;
    let world = mul(instance.worldFromObject, float4(vertex.position, 1.0));
    output.position = mul(pushConstants.clipFromWorld, world);
    output.normal = mul(instance.normalFromObject, vertex.normal);
    output.uv = vertex.uv;
    output.texel = float2(0.0);
    if (pushConstants.lightmapSize.x != 0)
    {
        let packed = pushConstants.lightmapUvs[vertexId];
        output.texel = float2(packed & 0xffff, packed >> 16) / 65535.0 * float2(pushConstants.lightmapSize);
    }
    return output;
}

// A value the screen must show as it is, as in shaders/gbuffer_view.slang.
float4 shown(float3 value)
{
    return float4(srgbToLinear(saturate(value)), 1.0);
}

// A pale color, far in hue from that of the next number: the golden ratio spreads any run of numbers evenly.
float3 tint(uint number)
{
    let hue = lerp(kFirstHue, kLastHue, float((number * 2654435769u) >> 8) / 16777216.0);
    let pure = saturate(abs(frac(hue + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0);
    return lerp(float3(1.0), pure, 0.55);
}

// 1 on the squares whose coordinates have an even sum, 0 on the others: their average over the pixel, which
// reads as a smooth gray of 0.5 where many squares fall into one pixel.
float checkerboard(float2 position)
{
    let width = max(fwidth(position), 1e-5);
    // Along each axis the squares are a wave of 1 and -1, whose integral is a triangle wave.
    let end = abs(frac((position + 0.5 * width) * 0.5) - 0.5);
    let start = abs(frac((position - 0.5 * width) * 0.5) - 0.5);
    let average = 2.0 * (start - end) / width;
    return 0.5 + 0.5 * average.x * average.y;
}

float4 surface(VertexOutput input)
{
    if (pushConstants.lightmapSize.x == 0)
    {
        return shown(kNoLayoutColor);
    }
    let shade = lerp(kDarkestShade, 1.0, 0.5 + 0.5 * dot(normalize(input.normal), kLightDirection));
    let square = lerp(kDarkSquare, kLightSquare, checkerboard(input.texel));
    return shown(tint(pushConstants.number) * (shade * square));
}

[shader("fragment")]
float4 psMain(VertexOutput input) : SV_Target0
{
    return surface(input);
}

// Materials with an alpha mask.
[shader("fragment")]
float4 psMasked(VertexOutput input) : SV_Target0
{
    let color = surface(input); // before the discard: it needs the derivatives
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
    return color;
}
