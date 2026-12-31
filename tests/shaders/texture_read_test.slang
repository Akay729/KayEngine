// SPDX-License-Identifier: MIT
// Copies a mip level of a texture, as the shaders see it, into a buffer: every texel, decompressed and with
// an sRGB texture already linear (tests/rhi/CompressedTextureTests.cpp).

import common.bindless;

// Scalar layout, 24 bytes. Mirrored by TextureReadConstants in CompressedTextureTests.cpp.
struct PushConstants
{
    float4* values; // 0: width * height of them, rows from the top
    uint texture;   // 8: Device::textureIndex
    uint level;     // 12
    uint2 size;     // 16: of the level
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(4, 4, 1)]
void csMain(uint3 texel : SV_DispatchThreadID)
{
    if (any(texel.xy >= pushConstants.size))
    {
        return;
    }
    pushConstants.values[texel.y * pushConstants.size.x + texel.x] =
        gTextures[pushConstants.texture].Load(int3(int2(texel.xy), int(pushConstants.level)));
}
