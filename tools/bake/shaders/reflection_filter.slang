// SPDX-License-Identifier: MIT
// One level of the cubemap of a reflection probe (bake::ReflectionFilter): in each direction, what a surface that
// faces it reflects of the picture when it is looked at from there, with the GGX lobe of a roughness. The split sum of
// Karis ("Real Shading in Unreal Engine 4", 2013): the other half is the table of render::DfgTable.

import common.bindless;
import common.math;

// Scalar layout, 40 bytes. Mirrored by GpuFilterConstants in tools/bake/src/ReflectionFilter.cpp.
struct PushConstants
{
    float3* texels;  // 0: of the level, its six faces one after the other
    uint picture;    // 8: into gCubeTextures, with all its mipmaps
    uint pictureSide; // 12
    uint side;       // 16: of the level
    float alpha;     // 20: the perceptual roughness squared
    uint first;      // 24: the texels of this dispatch
    uint count;      // 28
    uint samples;    // 32
    uint padding;    // 36
};

[[vk::push_constant]]
PushConstants pushConstants;

// math::cubeDirection.
float3 cubeDirection(uint face, float2 uv)
{
    let right = 2.0 * uv.x - 1.0;
    let down = 2.0 * uv.y - 1.0;
    switch (face)
    {
        case 0:
            return normalize(float3(1.0, -down, -right));
        case 1:
            return normalize(float3(-1.0, -down, right));
        case 2:
            return normalize(float3(right, 1.0, down));
        case 3:
            return normalize(float3(right, -1.0, -down));
        case 4:
            return normalize(float3(right, -down, 1.0));
        default:
            return normalize(float3(-right, -down, -1.0));
    }
}

// Two directions that make three axes with the unit vector `n` (Duff and others, "Building an Orthonormal Basis,
// Revisited", 2017).
void tangentsOf(float3 n, out float3 first, out float3 second)
{
    let signOfZ = n.z >= 0.0 ? 1.0 : -1.0;
    let a = -1.0 / (signOfZ + n.z);
    let b = n.x * n.y * a;
    first = float3(1.0 + signOfZ * n.x * n.x * a, signOfZ * b, -signOfZ * n.x);
    second = float3(b, signOfZ + n.y * n.y * a, -n.y);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 id: SV_DispatchThreadID)
{
    if (id.x >= pushConstants.count)
    {
        return;
    }
    let texel = pushConstants.first + id.x;
    let side = pushConstants.side;
    let inFace = texel % (side * side);
    let uv = (float2(inFace % side, inFace / side) + 0.5) / float(side);
    let normal = cubeDirection(texel / (side * side), uv);
    float3 tangent;
    float3 bitangent;
    tangentsOf(normal, tangent, bitangent);

    let a2 = pushConstants.alpha * pushConstants.alpha;
    let texelAngle = 4.0 * kPi / (6.0 * float(pushConstants.pictureSide) * float(pushConstants.pictureSide));
    var sum = float3(0.0);
    var weights = 0.0;
    for (uint i = 0; i < pushConstants.samples; ++i)
    {
        // The half vectors, as likely as the microfacets that face them: the points of Hammersley.
        let u = (float(i) + 0.5) / float(pushConstants.samples);
        let phi = 2.0 * kPi * float(reversebits(i)) * 2.3283064365386963e-10;
        let cosine2 = (1.0 - u) / (1.0 + (a2 - 1.0) * u);
        let cosine = sqrt(cosine2);
        // The normal is the view too: the light comes from twice the angle of the half vector.
        let nDotL = 2.0 * cosine2 - 1.0;
        if (nDotL <= 0.0)
        {
            continue;
        }
        let sine = 2.0 * cosine * sqrt(max(0.0, 1.0 - cosine2));
        let direction = tangent * (sine * cos(phi)) + bitangent * (sine * sin(phi)) + normal * nDotL;
        // Each sample stands for a part of the sphere, and reads the mipmap whose texels are about as large (Křivánek
        // and Colbert, "Real-time Shading with Filtered Importance Sampling", 2008).
        let d = (a2 - 1.0) * cosine2 + 1.0;
        let density = a2 / (4.0 * kPi * d * d);
        let sampleAngle = 1.0 / (float(pushConstants.samples) * density);
        let level = max(0.5 * log2(sampleAngle / texelAngle) + 1.0, 0.0);
        sum += gCubeTextures[pushConstants.picture]
                   .SampleLevel(gSamplers[kSamplerLinearClamp], direction, level)
                   .rgb *
               nDotL;
        weights += nDotL;
    }
    pushConstants.texels[texel] = sum / weights;
}
