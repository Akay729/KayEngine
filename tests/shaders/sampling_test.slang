// SPDX-License-Identifier: MIT
// Shader of the anisotropy test (tests/rhi/DrawTests.cpp): a full-screen triangle that samples a texture with
// the anisotropic sampler, the texture coordinates stretched along v, as on a floor seen at a grazing angle.

import common.bindless;

// Scalar layout, 8 bytes: texture at 0, stretch at 4. Mirrored by SamplingConstants in DrawTests.cpp.
struct PushConstants
{
    uint texture;  // Device::textureIndex of the sampled texture
    float stretch; // texels of v per pixel; u advances one texel per pixel
};

[[vk::push_constant]]
PushConstants pushConstants;

// One triangle over the whole target (as in shaders/fullscreen.slang): draw 3 vertices.
[shader("vertex")]
float4 vsFullscreen(uint vertexId : SV_VertexID) : SV_Position
{
    let uv = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// Each pixel covers one texel across u and `stretch` texels along v: a long, thin footprint. Plain trilinear
// filtering picks the mip level of the long side, anisotropic filtering that of the short side.
[shader("fragment")]
float4 psStretched(float4 position : SV_Position) : SV_Target0
{
    uint width;
    uint height;
    gTextures[pushConstants.texture].GetDimensions(width, height);
    let uv = position.xy / float2(width, height) * float2(1.0, pushConstants.stretch);
    return sampleTexture(pushConstants.texture, kSamplerLinearRepeat, uv);
}
