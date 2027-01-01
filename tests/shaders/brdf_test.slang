// SPDX-License-Identifier: MIT
// The functions of shaders/common/brdf.slang on a table of cases (tests/render/BrdfTests.cpp): csMain runs
// every function on each case and writes the results, which the test compares with its C++ reference.

import common.brdf;

// Scalar layout, 88 bytes. Mirrored by BrdfCase in tests/render/BrdfTests.cpp.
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
    float occlusion;       // 76: of the ambient light
    float2 dfg;            // 80: of the table, for the view and the roughness
};

// Scalar layout, 92 bytes. Mirrored by BrdfResult in tests/render/BrdfTests.cpp.
struct BrdfResult
{
    float3 brdf;        // 0: evaluateBrdf
    float3 ambient;     // 12: ambientRadiance, for a luminance of 1 and no occlusion
    float3 fresnel;     // 24: fresnelSchlick of the material's f0 at v·h
    float distribution; // 36: distributionGgx at n·h
    float visibility;   // 40: visibilitySmithGgxCorrelated
    float distance;     // 44: distanceAttenuation
    float spot;         // 48: spotAttenuation
    float3 bounces;     // 52: multiBounceOcclusion of the material's diffuse color
    float3 occluded;    // 64: ambientRadiance with the occlusion
    float3 bounced;     // 76: the same with the multiple bounces
    float specular;     // 88: specularOcclusion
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
    let nDotV = viewCosine(input.normal, input.toCamera);
    let view = brdfView(material, input.normal, input.toCamera, input.dfg);

    BrdfResult result;
    result.brdf = evaluateBrdf(material, view, input.toLight);
    result.ambient = ambientRadiance(material, nDotV, input.dfg, 1.0, 1.0, 1.0, false);
    result.fresnel = fresnelSchlick(material.f0, saturate(dot(input.toCamera, h)));
    result.distribution =
        distributionGgx(saturate(dot(input.normal, h)), dot(nCrossH, nCrossH), material.alpha);
    result.visibility = visibilitySmithGgxCorrelated(nDotV, nDotL, material.alpha);
    result.distance = distanceAttenuation(input.distanceSquared, input.invRangeSquared);
    result.spot = spotAttenuation(input.cosAngle, input.spotScale, input.spotOffset);
    result.bounces = multiBounceOcclusion(input.occlusion, material.diffuseColor);
    result.occluded = ambientRadiance(material, nDotV, input.dfg, 1.0, 1.0, input.occlusion, false);
    result.bounced = ambientRadiance(material, nDotV, input.dfg, 1.0, 1.0, input.occlusion, true);
    result.specular = specularOcclusion(input.occlusion, nDotV, material.alpha);
    pushConstants.results[index] = result;
}
