// SPDX-License-Identifier: MIT
// What a list of rays hits, for tests/rhi/RayQueryTests.cpp.

// Scalar layout, 32 bytes.
struct Ray
{
    float3 origin;
    float minDistance;
    float3 direction;
    float maxDistance;
};

// Scalar layout, 32 bytes. Distance -1: nothing was hit.
struct Hit
{
    float distance;
    float2 barycentrics;
    uint frontFace;
    uint instance;
    uint geometry;
    uint triangle;
    uint skipped; // the triangles that are not opaque, which the ray has gone through
};

struct PushConstants
{
    uint64_t scene; // Device::accelerationStructureAddress
    Ray* rays;
    Hit* hits;
    uint count;
    uint stopAtHoles; // 1: the triangles that are not opaque stop the rays too
};

[[vk::push_constant]]
ConstantBuffer<PushConstants> pushConstants;

[shader("compute")]
[numthreads(16, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= pushConstants.count)
    {
        return;
    }
    let source = pushConstants.rays[id.x];
    RayDesc ray;
    ray.Origin = source.origin;
    ray.TMin = source.minDistance;
    ray.Direction = source.direction;
    ray.TMax = source.maxDistance;
    Hit hit;
    hit.skipped = 0;
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(RaytracingAccelerationStructure(pushConstants.scene), RAY_FLAG_NONE, 0xff, ray);
    while (query.Proceed())
    {
        if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            continue;
        }
        if (pushConstants.stopAtHoles != 0)
        {
            query.CommitNonOpaqueTriangleHit();
        }
        else
        {
            hit.skipped += 1;
        }
    }
    hit.distance = -1.0;
    hit.barycentrics = float2(0.0);
    hit.frontFace = 0;
    hit.instance = 0;
    hit.geometry = 0;
    hit.triangle = 0;
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        hit.distance = query.CommittedRayT();
        hit.barycentrics = query.CommittedTriangleBarycentrics();
        hit.frontFace = query.CommittedTriangleFrontFace() ? 1 : 0;
        hit.instance = query.CommittedInstanceID();
        hit.geometry = query.CommittedGeometryIndex();
        hit.triangle = query.CommittedPrimitiveIndex();
    }
    pushConstants.hits[id.x] = hit;
}
