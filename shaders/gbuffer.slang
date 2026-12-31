// SPDX-License-Identifier: MIT
// The G-buffer pass (render::GBufferPass): draws the meshes of render::GpuAssets with their PBR
// metallic-roughness materials into the targets of common/gbuffer.slang. The camera comes from the frame
// constants (common/frame.slang); they, vertices, instances and materials are read through buffer addresses,
// textures through the bindless set. The entry points ending in Velocity also write the velocity target, how
// far each pixel has moved since the frame before, for the TAA and the view "Velocity". With a multisampled
// G-buffer (MSAA) the materials with an alpha mask use the entry points with Coverage, which turn the alpha
// into the samples the fragment covers instead of discarding it.

import common.bindless;
import common.frame;
import common.gbuffer;
import common.mesh;

// Scalar layout, 56 bytes: frame at 0, instances at 8, vertices at 16, materials at 24, instance at 32,
// material at 36, flags at 40, emissiveScale at 44, samples at 48. Mirrored by GBufferPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // this frame's constants: the camera
    Instance* instances;   // this frame's instances
    Vertex* vertices;      // the mesh's vertex buffer
    Material* materials;   // GpuAssets' material table
    uint instance;         // into instances
    uint material;         // into materials
    uint flags;            // kInstanceMirrored
    float emissiveScale;   // multiplies the light the materials emit; at 1 an emissive of 1 is 1 cd/m²
    uint samples;          // of the targets: 1, 2, 4 or 8
    uint unused;
};

[[vk::push_constant]]
PushConstants pushConstants;

struct VertexOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;    // world space
    float4 tangent : TANGENT;  // world space; w the handedness
    float2 uv : TEXCOORD0;
};

// The pipelines with the velocity target (render::GBufferTargets::velocity) also carry where the vertex is
// on the screen in this frame and in the one before, both without the jitter.
struct VelocityVertexOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
    float4 currentClip : TEXCOORD1;  // FrameConstants::unjitteredClipFromWorld of the vertex
    float4 previousClip : TEXCOORD2; // FrameConstants::previousClipFromWorld of its position the frame before
};

// The vertex in this frame: on the screen, with the jitter, and in world space.
VertexOutput transformVertex(uint vertexId)
{
    let vertex = pushConstants.vertices[vertexId];
    let instance = pushConstants.instances[pushConstants.instance];
    let world = mul(instance.worldFromObject, float4(vertex.position, 1.0));
    // The upper-left 3x3 of the world transform, which carries directions such as the tangent.
    let m = instance.worldFromObject;
    let worldFromObject3 = float3x3(m[0].xyz, m[1].xyz, m[2].xyz);
    VertexOutput output;
    output.position = mul(pushConstants.frame->clipFromWorld, world);
    output.normal = mul(instance.normalFromObject, vertex.normal);
    output.tangent = float4(mul(worldFromObject3, vertex.tangent.xyz), vertex.tangent.w);
    output.uv = vertex.uv;
    return output;
}

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    return transformVertex(vertexId);
}

[shader("vertex")]
VelocityVertexOutput vsMainVelocity(uint vertexId : SV_VertexID)
{
    let base = transformVertex(vertexId);
    let vertex = pushConstants.vertices[vertexId];
    let instance = pushConstants.instances[pushConstants.instance];
    let frame = pushConstants.frame;
    VelocityVertexOutput output;
    output.position = base.position;
    output.normal = base.normal;
    output.tangent = base.tangent;
    output.uv = base.uv;
    output.currentClip = mul(frame->unjitteredClipFromWorld,
                             mul(instance.worldFromObject, float4(vertex.position, 1.0)));
    output.previousClip = mul(frame->previousClipFromWorld,
                              mul(instance.previousWorldFromObject, float4(vertex.position, 1.0)));
    return output;
}

struct GBufferOutput
{
    float4 albedo : SV_Target0;
    float2 normal : SV_Target1;
    float4 material : SV_Target2;
    float4 hdr : SV_Target3;
};

// How a material with an alpha mask cuts its fragments: values of shade's `cut`.
static const uint kCutNone = 0;     // opaque materials: nothing to cut
static const uint kCutDiscard = 1;  // the fragments whose alpha is below the cutoff are discarded
static const uint kCutCoverage = 2; // with MSAA: the alpha says how many samples the fragment covers

// The samples a fragment of a masked material covers with MSAA, as a mask for SV_Coverage: the alpha, made to
// go from 0 to 1 within about one pixel around the cutoff (Golus, "Anti-aliased Alpha Test", 2017), times the
// samples. Its edges get the shades of the MSAA like those of the meshes, and stay as sharp as with discard.
uint alphaCoverage(float alpha, float cutoff)
{
    let sharpened = saturate((alpha - cutoff) / max(fwidth(alpha), 1e-4) + 0.5);
    let covered = uint(sharpened * float(pushConstants.samples) + 0.5);
    return (1u << covered) - 1u;
}

// The targets of a fragment; `coverage` gets the samples it covers with kCutCoverage, all of them otherwise.
// `sampleMask` holds the samples of the pixel that its triangle covers (SV_Coverage).
GBufferOutput shade(VertexOutput input, bool isFrontFace, uint sampleMask, uint cut, out uint coverage)
{
    let material = pushConstants.materials[pushConstants.material];
    var baseColor = material.baseColorFactor;
    if (material.baseColorTexture != kNoTexture)
    {
        baseColor *= sampleTexture(material.baseColorTexture, kSamplerLinearRepeat, input.uv);
    }
    coverage = 0xFFFFFFFF;
    if (cut == kCutDiscard && baseColor.a < material.alphaCutoff)
    {
        discard;
    }
    if (cut == kCutCoverage)
    {
        coverage = alphaCoverage(baseColor.a, material.alphaCutoff);
        if (coverage == 0)
        {
            discard;
        }
    }

    // A mirroring transform turns the winding: the faces the camera sees are clockwise, and the handedness
    // of the tangent space flips with it.
    let mirrored = (pushConstants.flags & kInstanceMirrored) != 0;
    let frontFace = isFrontFace != mirrored;
    var normal = normalize(input.normal);
    if (!frontFace)
    {
        normal = -normal; // the back face of a double-sided material: the others are culled
    }
    if (material.normalTexture != kNoTexture && input.tangent.w != 0.0)
    {
        // The tangent made perpendicular to the normal, which interpolation may have bent.
        let tangent = normalize(input.tangent.xyz - normal * dot(normal, input.tangent.xyz));
        let handedness = (input.tangent.w < 0.0 ? -1.0 : 1.0) * (mirrored ? -1.0 : 1.0);
        let bitangent = cross(normal, tangent) * handedness;
        // The cooked normal maps have x and y only (BC5): z follows from them, before the scale, which glTF
        // applies to x and y alone.
        let xy = sampleTexture(material.normalTexture, kSamplerLinearRepeat, input.uv).xy * 2.0 - 1.0;
        let z = sqrt(saturate(1.0 - dot(xy, xy)));
        let scaled = xy * material.normalScale;
        normal = normalize(tangent * scaled.x + bitangent * scaled.y + normal * z);
    }

    var roughness = material.roughnessFactor;
    var metallic = material.metallicFactor;
    if (material.metallicRoughnessTexture != kNoTexture)
    {
        let sample = sampleTexture(material.metallicRoughnessTexture, kSamplerLinearRepeat, input.uv);
        roughness *= sample.g;
        metallic *= sample.b;
    }
    var occlusion = 1.0;
    if (material.occlusionTexture != kNoTexture)
    {
        let sample = sampleTexture(material.occlusionTexture, kSamplerLinearRepeat, input.uv).r;
        occlusion = lerp(1.0, sample, material.occlusionStrength);
    }
    var emissive = material.emissive;
    if (material.emissiveTexture != kNoTexture)
    {
        emissive *= sampleTexture(material.emissiveTexture, kSamplerLinearRepeat, input.uv).rgb;
    }

    GBufferOutput output;
    output.albedo = float4(baseColor.rgb, occlusion);
    output.normal = octahedralEncode(normal);
    // With MSAA the alpha marks the samples of a fragment that leaves some of the pixel's samples to other
    // fragments, on the edges of its triangle or of its alpha mask: the pixels that the pass "Lighting" computes
    // sample by sample (common/msaa.slang). Always 0 with one sample.
    let allSamples = (1u << pushConstants.samples) - 1u;
    let partial = (sampleMask & coverage & allSamples) != allSamples;
    output.material = float4(roughness, metallic, 0.0, partial ? 1.0 : 0.0);
    // The emitted light: the pass "Lighting" adds the light the surface reflects.
    output.hdr = float4(min(emissive * pushConstants.emissiveScale, kMaxHdr), 1.0);
    return output;
}

// Opaque materials.
[shader("fragment")]
GBufferOutput psMain(VertexOutput input, bool isFrontFace : SV_IsFrontFace,
                     uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shade(input, isFrontFace, sampleMask, kCutNone, coverage);
}

// Materials with AlphaMode::Mask: a pipeline of its own, so that opaque ones keep the early depth test that
// discard would turn off.
[shader("fragment")]
GBufferOutput psMainMasked(VertexOutput input, bool isFrontFace : SV_IsFrontFace,
                           uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shade(input, isFrontFace, sampleMask, kCutDiscard, coverage);
}

// Materials with AlphaMode::Mask, with MSAA.
[shader("fragment")]
GBufferOutput psMainMaskedCoverage(VertexOutput input, bool isFrontFace : SV_IsFrontFace,
                                   uint sampleMask : SV_Coverage, out uint coverage : SV_Coverage)
{
    return shade(input, isFrontFace, sampleMask, kCutCoverage, coverage);
}

// The targets with the velocity: how far the surface has moved on the screen since the frame before, in
// texture coordinates (x right, y down; 1 is the whole image), so that it was at uv - velocity.
struct GBufferVelocityOutput
{
    float4 albedo : SV_Target0;
    float2 normal : SV_Target1;
    float4 material : SV_Target2;
    float4 hdr : SV_Target3;
    float2 velocity : SV_Target4;
};

// What velocity a surface gets when it was behind the camera in the frame before: more than the whole image,
// so the TAA finds no history for it.
static const float kNoHistoryVelocity = 2.0;

GBufferVelocityOutput shadeWithVelocity(VelocityVertexOutput input, bool isFrontFace, uint sampleMask,
                                        uint cut, out uint coverage)
{
    VertexOutput base;
    base.position = input.position;
    base.normal = input.normal;
    base.tangent = input.tangent;
    base.uv = input.uv;
    let targets = shade(base, isFrontFace, sampleMask, cut, coverage);
    GBufferVelocityOutput output;
    output.albedo = targets.albedo;
    output.normal = targets.normal;
    output.material = targets.material;
    output.hdr = targets.hdr;
    if (input.previousClip.w <= 1e-6)
    {
        output.velocity = float2(kNoHistoryVelocity);
    }
    else
    {
        let current = input.currentClip.xy / input.currentClip.w;
        let previous = input.previousClip.xy / input.previousClip.w;
        // From normalized device coordinates, +Y up, to texture coordinates, +Y down.
        output.velocity = (current - previous) * float2(0.5, -0.5);
    }
    return output;
}

[shader("fragment")]
GBufferVelocityOutput psMainVelocity(VelocityVertexOutput input, bool isFrontFace : SV_IsFrontFace,
                                     uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shadeWithVelocity(input, isFrontFace, sampleMask, kCutNone, coverage);
}

[shader("fragment")]
GBufferVelocityOutput psMainMaskedVelocity(VelocityVertexOutput input, bool isFrontFace : SV_IsFrontFace,
                                           uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shadeWithVelocity(input, isFrontFace, sampleMask, kCutDiscard, coverage);
}

[shader("fragment")]
GBufferVelocityOutput psMainMaskedCoverageVelocity(VelocityVertexOutput input,
                                                   bool isFrontFace : SV_IsFrontFace,
                                                   uint sampleMask : SV_Coverage,
                                                   out uint coverage : SV_Coverage)
{
    return shadeWithVelocity(input, isFrontFace, sampleMask, kCutCoverage, coverage);
}
