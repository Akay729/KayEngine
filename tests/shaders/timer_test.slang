// SPDX-License-Identifier: MIT
// Shader of the GPU timer tests (tests/rhi/TimerTests.cpp): a compute shader whose cost grows with a loop
// count, so that timers have work of known relative size to measure.

import common.bindless;

// Scalar layout, 8 bytes. Mirrored by BusyConstants in TimerTests.cpp.
struct PushConstants
{
    uint storageTexture; // Device::textureIndex of an Rgba16Float storage texture
    uint iterations;     // length of each thread's loop
};

[[vk::push_constant]]
PushConstants pushConstants;

// Each thread runs a chain of dependent operations and writes the result. The count is known only when the
// shader runs, and the chain has no shortcut, so the compiler can neither drop nor shorten the loop.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBusy(uint3 id : SV_DispatchThreadID)
{
    uint width;
    uint height;
    gStorageTexturesRgba16f[NonUniformResourceIndex(pushConstants.storageTexture)].GetDimensions(width, height);
    if (id.x >= width || id.y >= height)
    {
        return;
    }
    float value = float(id.x * width + id.y) / float(width * height);
    for (uint i = 0; i < pushConstants.iterations; ++i)
    {
        value = frac(value * 1.618034 + 0.1);
    }
    gStorageTexturesRgba16f[NonUniformResourceIndex(pushConstants.storageTexture)][id.xy] =
        float4(value, 0.0, 0.0, 1.0);
}
