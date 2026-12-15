// SPDX-License-Identifier: MIT
// The functions of shaders/common/brdf.slang on a table of cases (tests/render/BrdfTests.cpp): csMain runs
// every function on each case and writes the results, which the test compares with its C++ reference.

import common.brdf;

// Scalar layout, 76 bytes. Mirrored by BrdfCase in tests/render/BrdfTests.cpp.
struct BrdfCase
{
    float3 normal;         // 0: unit vectors
    float3 toLight;        // 12
    float3 toCamera;       // 24
    float3 baseColor;      // 36: linear
    float metallic;        // 48
    float roughness;       // 52: perceptual
    float distanceSquared; // 56: for distanceAttenuation
    float invRangeSquared; // 60
    float cosAngle;        // 64: for spotAttenuation
    float spotScale;       // 68
    float spotOffset;      // 72
};

// Scalar layout, 52 bytes. Mirrored by BrdfResult in tests/render/BrdfTests.cpp.
struct BrdfResult
{
    float3 brdf;        // 0: evaluateBrdf
    float3 ambient;     // 12: ambientRadiance, for a luminance of 1
    float3 fresnel;     // 24: fresnelSchlick of the material's f0 at v·h
    float distribution; // 36: distributionGgx at n·h
    float visibility;   // 40: visibilitySmithGgxCorrelated
    float distance;     // 44: distanceAttenuation
    float spot;         // 48: spotAttenuation
};

struct PushConstants
{
    BrdfCase* cases;
    BrdfResult* results;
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
    let material = brdfMaterial(input.baseColor, input.metallic, input.roughness);
    let h = normalize(input.toLight + input.toCamera);
    let nCrossH = cross(input.normal, h);
    let nDotL = saturate(dot(input.normal, input.toLight));
    let nDotV = max(dot(input.normal, input.toCamera), kMinNDotV);

    BrdfResult result;
    result.brdf = evaluateBrdf(material, input.normal, input.toLight, input.toCamera);
    result.ambient = ambientRadiance(material, input.normal, input.toCamera, 1.0);
    result.fresnel = fresnelSchlick(material.f0, saturate(dot(input.toCamera, h)));
    result.distribution =
        distributionGgx(saturate(dot(input.normal, h)), dot(nCrossH, nCrossH), material.alpha);
    result.visibility = visibilitySmithGgxCorrelated(nDotV, nDotL, material.alpha);
    result.distance = distanceAttenuation(input.distanceSquared, input.invRangeSquared);
    result.spot = spotAttenuation(input.cosAngle, input.spotScale, input.spotOffset);
    pushConstants.results[index] = result;
}
