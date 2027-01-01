// SPDX-License-Identifier: MIT
// The path tracer of the lightmaps (bake::PathTracer): the light that reaches each texel, computed with the ray
// queries of Vulkan. For the tools only: a game never loads it.
//
// The surfaces reflect the same light in every direction (Lambert), as much as their base color says, metals
// too. What hides the light is what the camera sees, from either side: the opaque surfaces, and the masked ones
// where they are not discarded.
//
// - csDirect adds the light that comes straight from each lamp whose light is all in the lightmaps, once: it has
//   no noise.
// - csIndirect adds samples of all the rest. Each follows a path that bounces among the surfaces, and at each of
//   them takes the light that it emits and the light that a lamp, chosen at random, sends to it.
import common.bindless;
import common.brdf;
import common.gbuffer;
import common.math;
import common.mesh;

// bake::LightmapTexel: 32 bytes.
struct Texel
{
    float3 position; // world space
    uint node;
    uint normal;          // octahedral, two 16-bit SNORM
    uint geometricNormal; // of the triangle
    uint pageAndX;
    uint yAndCoverage;
};

// The sums of a texel. Scalar layout, 56 bytes: mirrored by GpuTexelSums in tools/bake/src/PathTracer.cpp.
struct TexelSums
{
    float3 direct;            // lux
    float3 directDirection;   // unit vectors toward the light, times its luminance
    float3 indirect;          // of the samples, lux
    float3 indirectDirection; // as directDirection
    uint insideCount;         // paths whose first surface shows its back, or is nearer than PushConstants::gap
    uint litCount;            // paths that have found a light
};

// A part of a mesh: a geometry of its acceleration structure. Mirrored by GpuRayPart.
struct RayPart
{
    uint firstIndex;
    uint material;
    uint isSolid; // 1: the surface of a solid (assets::MeshPart::closed), whose back only who is inside sees
};

// A mesh in the world. Scalar layout, 128 bytes: mirrored by GpuRayInstance.
struct TracedInstance
{
    float4x4 worldFromObject;
    float3x3 normalFromObject;
    uint emits; // 0: the light of its emissive surfaces does not count
    Vertex* vertices;
    uint* indices;
    RayPart* parts;
};

// As Light in shaders/common/lights.slang, 56 bytes: mirrored by GpuBakeLight.
struct BakeLight
{
    float3 position;
    float invRangeSquared;
    float3 direction;
    float spotScale;
    float3 intensity; // linear color × intensity: candela, lux for a directional light
    float spotOffset;
    uint isDirectional;
    uint isBaked; // assets::BakeMode::Baked: what comes straight from it is in the lightmaps too
};

// 104 bytes: mirrored by GpuPathTracerConstants.
struct PushConstants
{
    uint64_t scene;            // 0: the acceleration structure
    Texel* texels;             // 8
    TexelSums* sums;           // 16
    TracedInstance* instances; // 24
    Material* materials;       // 32: render::GpuAssets' table
    BakeLight* lights;         // 40
    uint lightCount;           // 48
    uint firstTexel;           // 52
    uint texelCount;           // 56: from firstTexel
    uint firstSample;          // 60
    uint sampleCount;          // 64: from firstSample
    uint bounces;              // 68: the surfaces that a path meets at most
    uint seed;                 // 72
    float3 sky;                // 76: cd/m²
    float emissiveScale;       // 88
    float lightClearance;      // 92: meters: what is nearer to a lamp neither hides nor reflects it
    uint sureBounces;          // 96: after so many surfaces a path can end at random
    float gap;                 // 100: meters: in front of a texel, too little room to look at it
};

[[vk::push_constant]]
PushConstants gPush;

static const float kFar = 1.0e5; // meters

// --- Random numbers -------------------------------------------------------------------------------------------

// Four random numbers from four numbers: pcg4d of Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020.
uint4 hash(uint4 value)
{
    var v = value * 1664525u + 1013904223u;
    v.x += v.y * v.w;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v.w += v.y * v.z;
    v ^= v >> 16u;
    v.x += v.y * v.w;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v.w += v.y * v.z;
    return v;
}

// In [0, 1). They depend on where the texel is, on the sample and on the bounce, and not on how the work is split
// or on what other texels there are: the same seed gives the same light.
float4 randomAt(Texel texel, uint sample, uint bounce)
{
    let page = texel.pageAndX & 0xffffu;
    let x = texel.pageAndX >> 16;
    let y = texel.yAndCoverage & 0xffffu;
    return float4(hash(uint4(x | (y << 16), page | (bounce << 16), sample, gPush.seed)) >> 8) * 0x1.0p-24;
}

// A direction on the side of `normal`, the more likely the nearer to it, as its cosine.
float3 cosineDirection(float3 normal, float2 random)
{
    // The normal plus a point of the unit sphere.
    let z = 1.0 - 2.0 * random.x;
    let radius = sqrt(max(1.0 - z * z, 0.0));
    let angle = 2.0 * kPi * random.y;
    let sum = normal + float3(radius * cos(angle), radius * sin(angle), z);
    let lengthSquared = dot(sum, sum);
    return lengthSquared > 1e-8 ? sum * rsqrt(lengthSquared) : normal;
}

// --- Rays -----------------------------------------------------------------------------------------------------

float3 unpackNormal(uint packed)
{
    let components = int2(int(packed << 16), int(packed)) >> 16;
    return octahedralDecode(max(float2(components) / 32767.0, float2(-1.0)));
}

// Where a ray that leaves a surface starts, so that it does not meet the surface itself: a tenth of a millimeter
// away, more where the coordinates are so large that they do not tell it.
float3 leave(float3 position, float3 side)
{
    let largest = max(abs(position.x), max(abs(position.y), abs(position.z)));
    return position + side * max(1e-4, largest * 4e-6);
}

float2 uvAt(TracedInstance instance, uint firstIndex, float2 barycentrics)
{
    let a = instance.vertices[instance.indices[firstIndex]].uv;
    let b = instance.vertices[instance.indices[firstIndex + 1]].uv;
    let c = instance.vertices[instance.indices[firstIndex + 2]].uv;
    return a + (b - a) * barycentrics.x + (c - a) * barycentrics.y;
}

float4 readTexture(uint texture, float2 uv)
{
    return gTextures[NonUniformResourceIndex(texture)].SampleLevel(gSamplers[kSamplerLinearRepeat], uv, 0.0);
}

// Whether the material discards this point of the triangle. Only the masked ones get here: the others are opaque
// for the rays.
bool isHole(uint number, uint geometry, uint triangle, float2 barycentrics)
{
    let instance = gPush.instances[number];
    let part = instance.parts[geometry];
    let material = gPush.materials[part.material];
    var alpha = material.baseColorFactor.a;
    if (material.baseColorTexture != kNoTexture)
    {
        alpha *= readTexture(material.baseColorTexture, uvAt(instance, part.firstIndex + triangle * 3, barycentrics)).a;
    }
    return alpha < material.alphaCutoff;
}

// Follows the query to the surface it was looking for, passing through the holes.
void follow<let flags : uint>(inout RayQuery<flags> query)
{
    while (query.Proceed())
    {
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
            !isHole(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(),
                    query.CandidateTriangleBarycentrics()))
        {
            query.CommitNonOpaqueTriangleHit();
        }
    }
}

// Whether something is on the way.
bool isBlocked(float3 origin, float3 direction, float distance)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0;
    ray.TMax = distance;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
    query.TraceRayInline(RaytracingAccelerationStructure(gPush.scene), RAY_FLAG_NONE, 0xff, ray);
    follow(query);
    return query.CommittedStatus() != COMMITTED_NOTHING;
}

// What a ray meets.
struct Surface
{
    float3 position;
    float3 normal;          // interpolated, unit, on the side of the ray
    float3 geometricNormal; // of the triangle, unit, on the side of the ray
    float3 albedo;
    float3 emitted; // cd/m²
    bool isInside;  // the back of a solid, or of a surface with one side: the ray is inside something
};

// False: nothing, the sky.
bool findSurface(float3 origin, float3 direction, out Surface surface)
{
    surface = Surface();
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0;
    ray.TMax = kFar;
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(RaytracingAccelerationStructure(gPush.scene), RAY_FLAG_NONE, 0xff, ray);
    follow(query);
    if (query.CommittedStatus() == COMMITTED_NOTHING)
    {
        return false;
    }
    let instance = gPush.instances[query.CommittedInstanceID()];
    let part = instance.parts[query.CommittedGeometryIndex()];
    let material = gPush.materials[part.material];
    let isFront = query.CommittedTriangleFrontFace();
    if (!isFront && (part.isSolid != 0 || (material.flags & kMaterialDoubleSided) == 0))
    {
        surface.isInside = true;
        return true;
    }
    let firstIndex = part.firstIndex + query.CommittedPrimitiveIndex() * 3;
    let barycentrics = query.CommittedTriangleBarycentrics();
    let a = instance.vertices[instance.indices[firstIndex]];
    let b = instance.vertices[instance.indices[firstIndex + 1]];
    let c = instance.vertices[instance.indices[firstIndex + 2]];
    // From the vertices, and not along the ray: nearer to the surface, however far the ray has come from.
    let position = a.position + (b.position - a.position) * barycentrics.x + (c.position - a.position) * barycentrics.y;
    surface.position = mul(instance.worldFromObject, float4(position, 1.0)).xyz;
    let side = isFront ? 1.0 : -1.0;
    let geometric = mul(instance.normalFromObject, cross(b.position - a.position, c.position - a.position));
    surface.geometricNormal = normalize(geometric) * side;
    let normal = a.normal + (b.normal - a.normal) * barycentrics.x + (c.normal - a.normal) * barycentrics.y;
    surface.normal = normalize(mul(instance.normalFromObject, normal)) * side;
    if (!(dot(surface.normal, surface.geometricNormal) > 0.0))
    {
        surface.normal = surface.geometricNormal; // vertices that look elsewhere, or that have no normal
    }
    let uv = a.uv + (b.uv - a.uv) * barycentrics.x + (c.uv - a.uv) * barycentrics.y;
    surface.albedo = material.baseColorFactor.rgb;
    if (material.baseColorTexture != kNoTexture)
    {
        surface.albedo *= readTexture(material.baseColorTexture, uv).rgb;
    }
    surface.emitted = instance.emits != 0 ? material.emissive * gPush.emissiveScale : float3(0.0);
    if (instance.emits != 0 && material.emissiveTexture != kNoTexture)
    {
        surface.emitted *= readTexture(material.emissiveTexture, uv).rgb;
    }
    return true;
}

// --- Lamps ----------------------------------------------------------------------------------------------------

// The light of a lamp on a surface if nothing hides it, in lux.
struct Lamplight
{
    float3 illuminance;
    float3 toLamp;  // unit
    float distance; // how far a ray toward the lamp looks for what hides it
};

Lamplight lamplightAt(BakeLight lamp, float3 position, float3 normal, float3 geometricNormal)
{
    Lamplight light;
    light.illuminance = float3(0.0);
    var attenuation = 1.0;
    if (lamp.isDirectional != 0)
    {
        light.toLamp = -lamp.direction;
        light.distance = kFar;
    }
    else
    {
        // As in shaders/common/lights.slang: a lamp gives the same light, computed ahead or in the frame.
        let offset = lamp.position - position;
        let distanceSquared = dot(offset, offset);
        light.toLamp = distanceSquared > 0.0 ? offset * rsqrt(distanceSquared) : normal;
        light.distance = sqrt(distanceSquared) - gPush.lightClearance;
        attenuation = distanceAttenuation(distanceSquared, lamp.invRangeSquared) *
                      spotAttenuation(dot(lamp.direction, -light.toLamp), lamp.spotScale, lamp.spotOffset);
    }
    if (dot(geometricNormal, light.toLamp) > 0.0)
    {
        light.illuminance = lamp.intensity * (attenuation * max(dot(normal, light.toLamp), 0.0));
    }
    return light;
}

bool isLampHidden(Lamplight light, float3 position, float3 geometricNormal)
{
    return light.distance > 0.0 && isBlocked(leave(position, geometricNormal), light.toLamp, light.distance);
}

float luminanceOf(float3 color)
{
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}

// The light of all the lamps on a surface that reflects it, in lux, estimated with one ray: toward a lamp chosen
// at random, the more often the more light it would give.
//
// What is so near to a lamp that it does not hide it, its bulb or its shade, lets all of its light through: none
// is left to reflect. Otherwise the light would be there twice, and a bulb receives nearly all that a lamp gives.
float3 sampleLamps(float3 position, float3 normal, float3 geometricNormal, float random)
{
    var left = random; // a random number in [0, 1) again after each lamp
    var total = 0.0;
    var chosenWeight = 0.0;
    Lamplight chosen;
    chosen.illuminance = float3(0.0);
    chosen.toLamp = normal;
    chosen.distance = 0.0;
    for (uint i = 0; i < gPush.lightCount; ++i)
    {
        let light = lamplightAt(gPush.lights[i], position, normal, geometricNormal);
        let weight = light.distance > 0.0 ? luminanceOf(light.illuminance) : 0.0;
        if (weight <= 0.0)
        {
            continue;
        }
        total += weight;
        let probability = weight / total;
        if (left < probability)
        {
            chosen = light;
            chosenWeight = weight;
            left /= probability;
        }
        else
        {
            left = (left - probability) / (1.0 - probability);
        }
    }
    if (chosenWeight <= 0.0 || isLampHidden(chosen, position, geometricNormal))
    {
        return float3(0.0);
    }
    return chosen.illuminance * (total / chosenWeight);
}

// --- Entry points ---------------------------------------------------------------------------------------------

[shader("compute")]
[numthreads(64, 1, 1)]
void csDirect(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gPush.texelCount)
    {
        return;
    }
    let index = gPush.firstTexel + id.x;
    let texel = gPush.texels[index];
    let normal = unpackNormal(texel.normal);
    let geometricNormal = unpackNormal(texel.geometricNormal);
    TexelSums sums = TexelSums();
    for (uint i = 0; i < gPush.lightCount; ++i)
    {
        if (gPush.lights[i].isBaked == 0)
        {
            continue;
        }
        let light = lamplightAt(gPush.lights[i], texel.position, normal, geometricNormal);
        let luminance = luminanceOf(light.illuminance);
        if (luminance > 0.0 && !isLampHidden(light, texel.position, geometricNormal))
        {
            sums.direct += light.illuminance;
            sums.directDirection += light.toLamp * luminance;
        }
    }
    gPush.sums[index] = sums;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csIndirect(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gPush.texelCount)
    {
        return;
    }
    let index = gPush.firstTexel + id.x;
    let texel = gPush.texels[index];
    let texelNormal = unpackNormal(texel.normal);
    let texelGeometricNormal = unpackNormal(texel.geometricNormal);
    var sums = gPush.sums[index];
    for (uint sample = gPush.firstSample; sample < gPush.firstSample + gPush.sampleCount; ++sample)
    {
        var position = texel.position;
        var normal = texelNormal;
        var geometricNormal = texelGeometricNormal;
        var firstDirection = float3(0.0);
        var radiance = float3(0.0);  // that comes to the texel along the path, cd/m²
        var remaining = float3(1.0); // of the light of the next surface, after those already met
        for (uint bounce = 0; bounce < gPush.bounces; ++bounce)
        {
            let random = randomAt(texel, sample, bounce);
            let direction = cosineDirection(normal, random.xy);
            if (bounce == 0)
            {
                firstDirection = direction;
            }
            if (dot(direction, geometricNormal) <= 0.0)
            {
                break; // the interpolated normal leans: this direction goes into the surface
            }
            Surface surface;
            if (!findSurface(leave(position, geometricNormal), direction, surface))
            {
                radiance += remaining * gPush.sky;
                break;
            }
            let way = surface.position - position;
            if (bounce == 0 && (surface.isInside || dot(way, way) < gPush.gap * gPush.gap))
            {
                sums.insideCount += 1;
            }
            if (surface.isInside)
            {
                break;
            }
            radiance += remaining * surface.emitted;
            remaining *= surface.albedo;
            radiance += remaining * (1.0 / kPi) *
                        sampleLamps(surface.position, surface.normal, surface.geometricNormal, random.z);
            if (bounce + 1 >= gPush.sureBounces)
            {
                // The darker what is left, the sooner the path ends, and the more each of those that go on
                // counts: on average nothing changes ("Russian roulette").
                let chance = min(max(remaining.r, max(remaining.g, remaining.b)), 1.0);
                if (random.w >= chance)
                {
                    break;
                }
                remaining /= chance;
            }
            position = surface.position;
            normal = surface.normal;
            geometricNormal = surface.geometricNormal;
        }
        // The directions follow the cosine: each stands for π of the integral.
        let illuminance = radiance * kPi;
        sums.indirect += illuminance;
        sums.indirectDirection += firstDirection * luminanceOf(illuminance);
        sums.litCount += any(illuminance > 0.0) ? 1 : 0;
    }
    gPush.sums[index] = sums;
}
