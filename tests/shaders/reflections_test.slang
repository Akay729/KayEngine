// SPDX-License-Identifier: MIT
// reflectedLight of shaders/common/reflections.slang on a table of cases (tests/render/ReflectionsTests.cpp).

import common.reflections;

// Scalar layout, 52 bytes. Mirrored by ReflectionCase in tests/render/ReflectionsTests.cpp.
struct ReflectionCase
{
    float3 position; // 0
    float3 normal;   // 12: unit vectors
    float3 toCamera; // 24
    float3 ambient;  // 36
    float roughness; // 48
};

// Scalar layout, 32 bytes.
struct PushConstants
{
    ReflectionProbe* probes; // 0
    ReflectionCase* cases;   // 8
    float3* results;         // 16
    uint probeCount;         // 24
    uint caseCount;          // 28
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= pushConstants.caseCount)
    {
        return;
    }
    let input = pushConstants.cases[id.x];
    pushConstants.results[id.x] = reflectedLight(pushConstants.probes, pushConstants.probeCount, input.position,
                                                 input.normal, input.toCamera, input.roughness, input.ambient);
}
