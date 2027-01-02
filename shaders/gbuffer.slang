// SPDX-License-Identifier: MIT
// The G-buffer pass (render::GBufferPass): draws the meshes of render::GpuAssets with their PBR
// metallic-roughness materials (common/surface.slang) into the targets of common/gbuffer.slang. The camera
// comes from the frame constants (common/frame.slang); they, vertices, instances and materials are read
// through buffer addresses, textures through the bindless set. The entry points ending in Velocity also write
// the velocity target, how far each pixel has moved since the frame before, for the TAA and the view
// "Velocity". With a multisampled G-buffer (MSAA) the materials with an alpha mask use the entry points with
// Coverage, which turn the alpha into the samples the fragment covers instead of discarding it.
// shaders/gbuffer_lightmaps.slang compiles this file again with KAY_LIGHTMAPS defined, for the frames that show
// lightmaps: then every entry point also writes the light that the lightmap of the object has
// (common/lightmap.slang), or the one of the probes around it (common/probes.slang).

import common.bindless;
import common.frame;
import common.gbuffer;
import common.lightmap;
import common.mesh;
import common.probes;
import common.surface;

// Scalar layout, 84 bytes: draw at 0, lightmapUvs at 48, lightmapPlaces at 56, ambientLights at 64, lightmap at 72,
// ambientLight at 76, samples at 80.
// Mirrored by GBufferPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    DrawConstants draw;
    // Only with KAY_LIGHTMAPS:
    uint* lightmapUvs; // for each vertex, u in the low 16 bits and v in the high ones; only with a lightmap
    LightmapPlace* lightmapPlaces;
    AmbientLight* ambientLights;
    uint lightmap;     // into lightmapPlaces; 0 without a lightmap
    uint ambientLight; // into ambientLights; 0 without one. What has a lightmap does not use it
    uint samples;      // of the targets: 1, 2, 4 or 8
};

[[vk::push_constant]]
PushConstants pushConstants;

// First what the vertex shader gives to the fragments of shaders/forward.slang too, in the same locations.
struct MeshVertexOutput
{
    VertexOutput surface;
#ifdef KAY_LIGHTMAPS
    // In the page of its lightmap. With MSAA where the triangle covers the pixel, and not at its center, which can
    // be outside of it: there the page may hold another surface.
    centroid float2 lightmapUv : TEXCOORD3;
#endif
};

// The pipelines with the velocity target (render::GBufferTargets::velocity) also carry where the vertex is
// on the screen in this frame and in the one before, both without the jitter.
struct VelocityVertexOutput
{
    MeshVertexOutput mesh;
    float4 currentClip : TEXCOORD1;  // FrameConstants::unjitteredClipFromWorld of the vertex
    float4 previousClip : TEXCOORD2; // FrameConstants::previousClipFromWorld of its position the frame before
};

// The vertex in this frame: on the screen, with the jitter, and in world space.
MeshVertexOutput transformVertex(uint vertexId)
{
    let vertex = pushConstants.draw.vertices[vertexId];
    let instance = pushConstants.draw.instances[pushConstants.draw.instance];
    let world = mul(instance.worldFromObject, float4(vertex.position, 1.0));
    // The upper-left 3x3 of the world transform, which carries directions such as the tangent.
    let m = instance.worldFromObject;
    let worldFromObject3 = float3x3(m[0].xyz, m[1].xyz, m[2].xyz);
    MeshVertexOutput output;
    output.surface.position = mul(pushConstants.draw.frame->clipFromWorld, world);
    output.surface.normal = mul(instance.normalFromObject, vertex.normal);
    output.surface.tangent = float4(mul(worldFromObject3, vertex.tangent.xyz), vertex.tangent.w);
    output.surface.uv = vertex.uv;
#ifdef KAY_LIGHTMAPS
    output.lightmapUv = float2(0.0);
    if (pushConstants.lightmap != 0)
    {
        let place = pushConstants.lightmapPlaces[pushConstants.lightmap];
        let packed = pushConstants.lightmapUvs[vertexId];
        output.lightmapUv = place.offset + float2(packed & 0xffff, packed >> 16) * (1.0 / 65535.0) * place.scale;
    }
#endif
    return output;
}

[shader("vertex")]
MeshVertexOutput vsMain(uint vertexId : SV_VertexID)
{
    return transformVertex(vertexId);
}

[shader("vertex")]
VelocityVertexOutput vsMainVelocity(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.draw.vertices[vertexId];
    let instance = pushConstants.draw.instances[pushConstants.draw.instance];
    let frame = pushConstants.draw.frame;
    VelocityVertexOutput output;
    output.mesh = transformVertex(vertexId);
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
#ifdef KAY_LIGHTMAPS
    // The light of the lightmap, as lightmapLuminance gives it, or of the probes; 0 without either.
    float3 indirect : SV_Target4;
#endif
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
GBufferOutput shade(MeshVertexOutput mesh, bool isFrontFace, uint sampleMask, uint cut, out uint coverage)
{
    let input = mesh.surface;
    let material = pushConstants.draw.materials[pushConstants.draw.material];
    let baseColor = baseColorAt(material, input.uv, pushConstants.draw.frame->mipBias);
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

    let surface = surfaceAt(material, baseColor, input, isFrontFace, pushConstants.draw.flags,
                             pushConstants.draw.frame->mipBias);
    GBufferOutput output;
    output.albedo = float4(surface.baseColor, surface.occlusion);
    output.normal = octahedralEncode(surface.normal);
    // With MSAA the alpha marks the samples of a fragment that leaves some of the pixel's samples to other
    // fragments, on the edges of its triangle or of its alpha mask: the pixels that the pass "Lighting" computes
    // sample by sample (common/msaa.slang). Always 0 with one sample.
    let allSamples = (1u << pushConstants.samples) - 1u;
    let partial = (sampleMask & coverage & allSamples) != allSamples;
    output.material = float4(surface.roughness, surface.metallic, 0.0, partial ? 1.0 : 0.0);
    // The emitted light: the pass "Lighting" adds the light the surface reflects.
    output.hdr = float4(min(surface.emitted * pushConstants.draw.emissiveScale, kMaxHdr), 1.0);
#ifdef KAY_LIGHTMAPS
    output.indirect = float3(0.0);
    if (pushConstants.lightmap != 0)
    {
        // The lightmap is of the front side: the back of a thin surface, such as a curtain, shows the same light.
        let side = surface.isFront ? 1.0 : -1.0;
        let light = lightmapLuminance(pushConstants.lightmapPlaces[pushConstants.lightmap], mesh.lightmapUv,
                                      surface.normal * side, surface.smoothNormal * side,
                                      material.normalTexture != kNoTexture);
        output.indirect = min(light, kMaxHdr);
    }
    else if (pushConstants.ambientLight != 0)
    {
        output.indirect =
            min(ambientLuminance(pushConstants.ambientLights[pushConstants.ambientLight], surface.normal), kMaxHdr);
    }
#endif
    return output;
}

// Opaque materials.
[shader("fragment")]
GBufferOutput psMain(MeshVertexOutput input, bool isFrontFace : SV_IsFrontFace,
                     uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shade(input, isFrontFace, sampleMask, kCutNone, coverage);
}

// Materials with AlphaMode::Mask: a pipeline of its own, so that opaque ones keep the early depth test that
// discard would turn off.
[shader("fragment")]
GBufferOutput psMainMasked(MeshVertexOutput input, bool isFrontFace : SV_IsFrontFace,
                           uint sampleMask : SV_Coverage)
{
    uint coverage;
    return shade(input, isFrontFace, sampleMask, kCutDiscard, coverage);
}

// Materials with AlphaMode::Mask, with MSAA.
[shader("fragment")]
GBufferOutput psMainMaskedCoverage(MeshVertexOutput input, bool isFrontFace : SV_IsFrontFace,
                                   uint sampleMask : SV_Coverage, out uint coverage : SV_Coverage)
{
    return shade(input, isFrontFace, sampleMask, kCutCoverage, coverage);
}

// The targets with the velocity: how far the surface has moved on the screen since the frame before, in
// texture coordinates (x right, y down; 1 is the whole image), so that it was at uv - velocity.
struct GBufferVelocityOutput
{
    GBufferOutput targets;
#ifdef KAY_LIGHTMAPS
    float2 velocity : SV_Target5;
#else
    float2 velocity : SV_Target4;
#endif
};

// What velocity a surface gets when it was behind the camera in the frame before: more than the whole image,
// so the TAA finds no history for it.
static const float kNoHistoryVelocity = 2.0;

GBufferVelocityOutput shadeWithVelocity(VelocityVertexOutput input, bool isFrontFace, uint sampleMask,
                                        uint cut, out uint coverage)
{
    GBufferVelocityOutput output;
    output.targets = shade(input.mesh, isFrontFace, sampleMask, cut, coverage);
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
