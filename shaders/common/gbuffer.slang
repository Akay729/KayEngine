// SPDX-License-Identifier: MIT
// The G-buffer as shaders see it: the material table that render::GpuAssets fills, and the encoding of the
// normals. shaders/gbuffer.slang writes the G-buffer; the passes that read it (the view of the targets,
// shaders/ambient_occlusion.slang, shaders/lighting.slang) import this module too: `import common.gbuffer;`.
//
// The targets (ARCHITECTURE.md §5), in the order of render::GBufferTargets:
//   0 albedo    RGBA8_SRGB     base color; the occlusion of the material's map in alpha
//   1 normal    RG16_SNORM     world-space normal, octahedral (octahedralEncode)
//   2 material  RGBA8_UNORM    roughness, metallic, shading model (0: standard), free
//   3 hdr       RGBA16_SFLOAT  emitted light; the lighting pass adds the reflected light to it
//   indirect    B10G11R11      only in the frames that show lightmaps: their light, as the luminance that the
//                              same light from all around would have; 0 where there is none
//   depth       D32_SFLOAT     reversed Z
module gbuffer;

// The largest value a pass writes into hdr: half of the largest half-precision float, 65504, so that the
// emitted light and the reflected one added to it stay finite. The reflection of a lamp on polished metal goes
// far beyond, and an infinite pixel would spread to its neighbors when the image is stretched.
public static const float kMaxHdr = 32752.0;

// Bits of Material::flags.
public static const uint kMaterialAlphaMask = 1;   // fragments whose alpha is below alphaCutoff are discarded
public static const uint kMaterialDoubleSided = 2; // back faces are drawn too, with the normal turned to them

// Scalar layout, 72 bytes: the offsets are in the comments. Mirrored by GpuMaterial in
// engine/render/src/GpuTypes.h.
public struct Material
{
    public float4 baseColorFactor;        // 0: linear RGBA
    public float3 emissive;               // 16: linear RGB, emissiveFactor * emissiveStrength
    public float metallicFactor;          // 28
    public float roughnessFactor;         // 32
    public float normalScale;             // 36
    public float occlusionStrength;       // 40
    public float alphaCutoff;             // 44
    public uint baseColorTexture;         // 48: Device::textureIndex of an sRGB texture, or kNoTexture
    public uint metallicRoughnessTexture; // 52: linear; roughness in green, metallic in blue
    public uint normalTexture;            // 56: linear; tangent space
    public uint occlusionTexture;         // 60: linear; occlusion in red
    public uint emissiveTexture;          // 64: sRGB
    public uint flags;                    // 68: kMaterial*
};

float2 signNotZero(float2 value)
{
    return float2(value.x >= 0.0 ? 1.0 : -1.0, value.y >= 0.0 ? 1.0 : -1.0);
}

// A unit vector folded onto the octahedron and flattened to [-1, 1]²: two components that an RG16_SNORM
// target stores with an error well below a hundredth of a degree.
public float2 octahedralEncode(float3 normal)
{
    var folded = normal / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    if (folded.z < 0.0)
    {
        folded.xy = (1.0 - abs(folded.yx)) * signNotZero(folded.xy);
    }
    return folded.xy;
}

// The unit vector of octahedralEncode.
public float3 octahedralDecode(float2 encoded)
{
    var normal = float3(encoded, 1.0 - abs(encoded.x) - abs(encoded.y));
    if (normal.z < 0.0)
    {
        normal.xy = (1.0 - abs(normal.yx)) * signNotZero(normal.xy);
    }
    return normalize(normal);
}
