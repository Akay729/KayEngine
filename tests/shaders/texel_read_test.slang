// SPDX-License-Identifier: MIT
// Reads one texel of a texture as the shaders see it, decoded (an sRGB texture comes out linear), into a
// buffer: tests/render/LightingTests.cpp feeds its reference with the albedo of the G-buffer as the GPU
// decodes it, which on some drivers (llvmpipe) differs from the exact sRGB curve by a few tenths of a percent.

import common.bindless;

// Scalar layout, 20 bytes. Mirrored by TexelReadConstants in tests/render/LightingTests.cpp.
struct PushConstants
{
    float4* values; // 0: where the texel goes
    uint texture;   // 8: Device::textureIndex
    uint2 texel;    // 12
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(1, 1, 1)]
void csMain()
{
    pushConstants.values[0] = gTextures[pushConstants.texture].Load(int3(int2(pushConstants.texel), 0));
}
