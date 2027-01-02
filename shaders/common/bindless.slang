// SPDX-License-Identifier: MIT
// The engine's only descriptor set (set 0), as seen by shaders: the mirror of
// engine/rhi/include/kay/rhi/Bindless.h, so change both together. Import it with `import common.bindless;`.
//
// A texture is addressed by the value of Device::textureIndex, passed in push constants or in a buffer. When
// the index can differ between the invocations of one draw or dispatch, wrap it in NonUniformResourceIndex()
// (sampleTexture does).
module bindless;

// Binding 0: every sampled texture. Only the slots of live textures hold valid descriptors.
[[vk::binding(0, 0)]]
public Texture2D gTextures[];

// Binding 1: the fixed samplers, indexed by the kSampler* constants below.
[[vk::binding(1, 0)]]
public SamplerState gSamplers[];

// Binding 2: storage textures. A storage image declares its format, so each format gets its own declaration
// of the same binding; add one when a pass needs another format.
[[vk::binding(2, 0)]]
[[vk::image_format("rgba16f")]]
public RWTexture2D<float4> gStorageTexturesRgba16f[];

// Binding 3: the fixed comparison samplers, indexed by the kComparisonSampler* constants below. A binding of
// their own: Slang does not let two declarations of different types share one.
[[vk::binding(3, 0)]]
public SamplerComparisonState gComparisonSamplers[];

// Binding 4: the sampled textures with more than one sample, the targets of the MSAA (rhi::TextureDesc::samples),
// read one sample at a time with Load. A binding of their own, for the same reason.
[[vk::binding(4, 0)]]
public Texture2DMS<float4> gTexturesMultisampled[];

// Binding 5: the cubemaps (rhi::TextureDesc::cube), read by direction. A binding of their own, for the same reason.
[[vk::binding(5, 0)]]
public TextureCube gCubeTextures[];

// A texture index that names no texture: a material slot without one, or a texture a pass does without.
public static const uint kNoTexture = 0xFFFFFFFF;

// Indices of the fixed samplers in gSamplers (kSampler* in Bindless.h).
public static const uint kSamplerLinearRepeat = 0;  // trilinear, anisotropic, repeated: surfaces
public static const uint kSamplerLinearClamp = 1;   // trilinear, clamped to the edge: full-screen passes
public static const uint kSamplerNearestRepeat = 2; // pixel art, lookup tables
public static const uint kSamplerNearestClamp = 3;  // one texel of a render target

// Indices of the fixed comparison samplers in gComparisonSamplers (kComparisonSampler* in Bindless.h).
public static const uint kComparisonSamplerShadow = 0; // shadow maps: bilinear, far plane outside the texture

// Samples texture `textureIndex` with fixed sampler `samplerIndex`.
public float4 sampleTexture(uint textureIndex, uint samplerIndex, float2 uv)
{
    return gTextures[NonUniformResourceIndex(textureIndex)].Sample(gSamplers[samplerIndex], uv);
}

// The same from a mip level `mipBias` levels coarser, or finer when it is negative.
public float4 sampleTexture(uint textureIndex, uint samplerIndex, float2 uv, float mipBias)
{
    return gTextures[NonUniformResourceIndex(textureIndex)].SampleBias(gSamplers[samplerIndex], uv, mipBias);
}

// Samples, with a bilinear filter, the top-left part of texture `textureIndex`: `part` of each side
// (RenderGraph::usedPart), 1 for all of it. `uv` goes from 0 to 1 within that part, and beyond its edge its last
// texels are repeated, never the undefined ones outside. Mip level 0, so it works in any control flow.
public float4 samplePart(uint textureIndex, float2 uv, float2 part)
{
    let texture = gTextures[NonUniformResourceIndex(textureIndex)];
    uint width = 0;
    uint height = 0;
    texture.GetDimensions(width, height);
    let last = part - 0.5 / float2(float(width), float(height));
    return texture.SampleLevel(gSamplers[kSamplerLinearClamp], min(uv * part, last), 0.0);
}

// Sample `sampleIndex` of texel `texel` of texture `textureIndex`: in gTexturesMultisampled for a texture of
// more than one sample (`multisampled`), otherwise in gTextures, where only sample 0 exists.
public float4 loadSample(uint textureIndex, int2 texel, uint sampleIndex, bool multisampled)
{
    if (multisampled)
    {
        return gTexturesMultisampled[textureIndex].Load(texel, int(sampleIndex));
    }
    return gTextures[textureIndex].Load(int3(texel, 0));
}

// Compares `depth` with the texels of depth texture `textureIndex` around `uv`, through the shadow sampler: the
// fraction of the 2 x 2 texels, weighted as in bilinear filtering, that `depth` is nearer than or as near as
// (reversed Z). Outside the texture every depth passes. Reads mip level 0, so it works in any control flow.
public float compareDepth(uint textureIndex, float2 uv, float depth)
{
    return gTextures[NonUniformResourceIndex(textureIndex)].SampleCmpLevelZero(
        gComparisonSamplers[kComparisonSamplerShadow], uv, depth);
}
