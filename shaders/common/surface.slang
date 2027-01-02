// SPDX-License-Identifier: MIT
// The surface of a mesh of render::GpuAssets where a fragment sees it: its material, with the textures read. The
// same for the opaque surfaces of the G-buffer (shaders/gbuffer.slang) and for the transparent ones
// (shaders/forward.slang). `import common.surface;`.
module surface;

import common.bindless;
import common.frame;
import common.gbuffer;
import common.mesh;

// What the push constants of the passes that draw the meshes with their materials start with: every draw changes
// vertices, instance, material and flags. Scalar layout, 48 bytes: the offsets are in the comments. Mirrored by
// GpuDrawConstants in engine/render/src/GpuTypes.h.
public struct DrawConstants
{
    public FrameConstants* frame; // 0: this frame's constants: the camera
    public Instance* instances;   // 8: this frame's instances
    public Vertex* vertices;      // 16: the mesh's vertex buffer
    public Material* materials;   // 24: GpuAssets' material table
    public uint instance;         // 32: into instances
    public uint material;         // 36: into materials
    public uint flags;            // 40: kInstanceMirrored
    public float emissiveScale;   // 44: multiplies the light the materials emit; at 1 an emissive of 1 is 1 cd/m²
};

// What the vertex shader (vsMain of shaders/gbuffer.slang) gives the fragments.
public struct VertexOutput
{
    public float4 position : SV_Position;
    public float3 normal : NORMAL;   // world space
    public float4 tangent : TANGENT; // world space; w the handedness
    public float2 uv : TEXCOORD0;
};

public struct Surface
{
    public float3 baseColor; // linear
    public float3 normal;    // world space, unit, on the side that the camera sees
    public float3 smoothNormal; // the same without the normal map
    public bool isFront;        // the camera sees the front of the surface
    public float roughness;  // perceptual
    public float metallic;
    public float occlusion; // of the ambient light, from the material's map: 1 where nothing hides it
    public float3 emitted;  // linear, before DrawConstants::emissiveScale
};

// The base color of a material, with how opaque it is in alpha. On its own, because a material can discard a
// fragment by its alpha, and the rest is then for nothing. `mipBias` is FrameConstants::mipBias.
public float4 baseColorAt(Material material, float2 uv, float mipBias)
{
    var baseColor = material.baseColorFactor;
    if (material.baseColorTexture != kNoTexture)
    {
        baseColor *= sampleTexture(material.baseColorTexture, kSamplerLinearRepeat, uv, mipBias);
    }
    return baseColor;
}

// The surface of a fragment, whose base color is `baseColor`. `drawFlags` are DrawConstants::flags.
public Surface surfaceAt(Material material, float4 baseColor, VertexOutput input, bool isFrontFace,
                         uint drawFlags, float mipBias)
{
    // A mirroring transform turns the winding: the faces the camera sees are clockwise, and the handedness
    // of the tangent space flips with it.
    let mirrored = (drawFlags & kInstanceMirrored) != 0;
    let frontFace = isFrontFace != mirrored;
    var normal = normalize(input.normal);
    if (!frontFace)
    {
        normal = -normal; // the back face of a double-sided material: the others are culled
    }
    let smoothNormal = normal;
    if (material.normalTexture != kNoTexture && input.tangent.w != 0.0)
    {
        // The tangent made perpendicular to the normal, which interpolation may have bent.
        let tangent = normalize(input.tangent.xyz - normal * dot(normal, input.tangent.xyz));
        let handedness = (input.tangent.w < 0.0 ? -1.0 : 1.0) * (mirrored ? -1.0 : 1.0);
        let bitangent = cross(normal, tangent) * handedness;
        // The cooked normal maps have x and y only (BC5): z follows from them, before the scale, which glTF
        // applies to x and y alone.
        let xy = sampleTexture(material.normalTexture, kSamplerLinearRepeat, input.uv, mipBias).xy * 2.0 - 1.0;
        let z = sqrt(saturate(1.0 - dot(xy, xy)));
        let scaled = xy * material.normalScale;
        normal = normalize(tangent * scaled.x + bitangent * scaled.y + normal * z);
    }

    var roughness = material.roughnessFactor;
    var metallic = material.metallicFactor;
    if (material.metallicRoughnessTexture != kNoTexture)
    {
        let sample = sampleTexture(material.metallicRoughnessTexture, kSamplerLinearRepeat, input.uv, mipBias);
        roughness *= sample.g;
        metallic *= sample.b;
    }
    var occlusion = 1.0;
    if (material.occlusionTexture != kNoTexture)
    {
        let sample = sampleTexture(material.occlusionTexture, kSamplerLinearRepeat, input.uv, mipBias).r;
        occlusion = lerp(1.0, sample, material.occlusionStrength);
    }
    var emissive = material.emissive;
    if (material.emissiveTexture != kNoTexture)
    {
        emissive *= sampleTexture(material.emissiveTexture, kSamplerLinearRepeat, input.uv, mipBias).rgb;
    }

    Surface surface;
    surface.baseColor = baseColor.rgb;
    surface.normal = normal;
    surface.smoothNormal = smoothNormal;
    surface.isFront = frontFace;
    surface.roughness = roughness;
    surface.metallic = metallic;
    surface.occlusion = occlusion;
    surface.emitted = emissive;
    return surface;
}
