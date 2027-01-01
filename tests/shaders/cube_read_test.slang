// SPDX-License-Identifier: MIT
// Samples a cubemap in the directions of a buffer, and writes what it reads into another
// (tests/rhi/CubeTextureTests.cpp).

import common.bindless;

// Scalar layout, 32 bytes. Mirrored by CubeReadConstants in CubeTextureTests.cpp.
struct PushConstants
{
    float3* directions; // 0
    float4* values;     // 8: one for each direction
    uint count;         // 16
    uint texture;       // 20: Device::textureIndex
    uint sampler;       // 24: kSampler*
    float level;        // 28
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x < pushConstants.count)
    {
        pushConstants.values[thread.x] = gCubeTextures[pushConstants.texture].SampleLevel(
            gSamplers[pushConstants.sampler], pushConstants.directions[thread.x], pushConstants.level);
    }
}
