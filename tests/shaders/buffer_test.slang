// SPDX-License-Identifier: MIT
// Shader of the buffer barrier tests (tests/rhi/BufferTests.cpp and DrawTests.cpp): a compute shader that
// writes a buffer through its address, for the dispatch, the draw or the CPU that reads it next.

// Scalar layout, 20 bytes. Mirrored by StepConstants in the tests.
struct PushConstants
{
    uint* source;
    uint* destination; // may be the same buffer: each thread reads and writes its own element
    uint count;        // elements
};

[[vk::push_constant]]
PushConstants pushConstants;

// destination[i] = 3 source[i] + i: each step depends on the one before, so one that ran too early, or read
// old values, changes the result of all those that follow.
[shader("compute")]
[numthreads(64, 1, 1)]
void csStep(uint3 id : SV_DispatchThreadID)
{
    if (id.x < pushConstants.count)
    {
        pushConstants.destination[id.x] = 3 * pushConstants.source[id.x] + id.x;
    }
}
