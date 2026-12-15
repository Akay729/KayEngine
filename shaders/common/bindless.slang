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

// A texture index that names no texture: a material slot without one, or a texture a pass does without.
public static const uint kNoTexture = 0xFFFFFFFF;

// Indices of the fixed samplers in gSamplers (kSampler* in Bindless.h).
public static const uint kSamplerLinearRepeat = 0;  // trilinear, anisotropic, repeated: surfaces
public static const uint kSamplerLinearClamp = 1;   // trilinear, clamped to the edge: full-screen passes
public static const uint kSamplerNearestRepeat = 2; // pixel art, lookup tables
public static const uint kSamplerNearestClamp = 3;  // one texel of a render target

// Samples texture `textureIndex` with fixed sampler `samplerIndex`.
public float4 sampleTexture(uint textureIndex, uint samplerIndex, float2 uv)
{
    return gTextures[NonUniformResourceIndex(textureIndex)].Sample(gSamplers[samplerIndex], uv);
}
