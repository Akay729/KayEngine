// SPDX-License-Identifier: MIT
// The functions of shaders/common/tonemap.slang and shaders/common/exposure.slang on a table of cases
// (tests/render/TonemapTests.cpp): csMain runs every function on each case and writes the results, which the
// test compares with its C++ reference.

import common.exposure;
import common.tonemap;

// Scalar layout, 32 bytes. Mirrored by TonemapCase in tests/render/TonemapTests.cpp.
struct TonemapCase
{
    float3 color;    // 0: linear, exposed: for the curves and for ditherSrgb8
    float noise;     // 12: for ditherSrgb8
    float2 pixel;    // 16: for ditherNoise
    float ev100;     // 24: for exposureFromEv100
    float luminance; // 28: for ev100FromLuminance
};

// Scalar layout, 64 bytes. Mirrored by TonemapResult in tests/render/TonemapTests.cpp.
struct TonemapResult
{
    float3 pbrNeutral;  // 0: applyTonemapper with each kTonemapper*
    float3 aces;        // 12
    float3 none;        // 24
    float3 dithered;    // 36: ditherSrgb8
    float ditherNoise;  // 48
    float luminance;    // 52: luminanceOf
    float exposure;     // 56: exposureFromEv100
    float ev100;        // 60: ev100FromLuminance
};

struct PushConstants
{
    TonemapCase* cases;
    TonemapResult* results;
    uint count;
};

[[vk::push_constant]]
PushConstants pushConstants;

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID)
{
    let index = id.x;
    if (index >= pushConstants.count)
    {
        return;
    }
    let input = pushConstants.cases[index];
    TonemapResult result;
    result.pbrNeutral = applyTonemapper(kTonemapperPbrNeutral, input.color);
    result.aces = applyTonemapper(kTonemapperAces, input.color);
    result.none = applyTonemapper(kTonemapperNone, input.color);
    result.dithered = ditherSrgb8(input.color, input.noise);
    result.ditherNoise = ditherNoise(input.pixel);
    result.luminance = luminanceOf(input.color);
    result.exposure = exposureFromEv100(input.ev100);
    result.ev100 = ev100FromLuminance(input.luminance);
    pushConstants.results[index] = result;
}
