// SPDX-License-Identifier: MIT
// The lists of the clusters (render::LightClustersPass, common/clusters.slang): for each cluster of the view
// the lights whose range touches it, and for a spot light its cone too. One thread for each cluster. The
// threads of a group first find together the lights that touch the block of all their clusters, then each one
// compares its own with those alone: with a thousand lights almost all of them stop at the first step.

import common.clusters;
import common.frame;

// The clusters of a group, a block of the grid that divides it exactly.
static const uint kGroupColumns = 4;
static const uint kGroupRows = 3;
static const uint kGroupSlices = 4;
static const uint3 kGroupClusters = uint3(kGroupColumns, kGroupRows, kGroupSlices);
static const uint kGroupThreads = kGroupColumns * kGroupRows * kGroupSlices;
// As many as render::LightingPass::kMaxLights.
static const uint kMaxLights = 1024;

// Scalar layout, 40 bytes. Mirrored by GpuClusterLight in engine/render/src/GpuTypes.h: what the pass needs of
// a light, in the camera's space.
struct ClusterLight
{
    float3 position;  // 0: meters; the camera looks along -Z
    float radius;     // 12: the light does not reach beyond it
    float3 direction; // 16: unit vector a spot light shines along
    float cosOuter;   // 28: of the angle where the cone of a spot light ends; kNoCone for the others
    float sinOuter;   // 32
    uint light;       // 36: into the lights of the view
};

static const float kNoCone = -2.0;

// Scalar layout, 12 bytes. Mirrored by GpuClusterStatistics in engine/render/src/GpuTypes.h: the CPU writes
// zeros before the frame, and reads it once the GPU has finished.
struct ClusterStatistics
{
    uint most;       // lights in the fullest cluster, with those that did not fit
    uint overflowed; // clusters with more lights than fit
    uint entries;    // the sum of the lengths of the lists
};

// Scalar layout, 40 bytes: frame at 0, lights at 8, clusters at 16, statistics at 24, lightCount at 32,
// maxLights at 36. Mirrored by LightClustersPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame;
    ClusterLight* lights;
    uint* clusters; // the lists, one after the other (clusterListStart)
    ClusterStatistics* statistics;
    uint lightCount; // at most kMaxLights
    uint maxLights;  // that a list holds
};

[[vk::push_constant]]
PushConstants pushConstants;

struct Bounds
{
    float3 min;
    float3 max;
};

// Where the line of sight through `uv` (0 to 1, from the top left corner of the image) is one meter away from
// the camera along its axis.
float2 sightAt(float2 uv)
{
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 1.0, 1.0);
    let view = mul(pushConstants.frame->viewFromClip, clip);
    return view.xy / -view.z;
}

// The box, in the camera's space, around the clusters from `first` to the one before `end` on each axis. A
// little larger than they are, a pixel on each side and a thousandth in depth: for the samples of the MSAA, and
// so that the rounding never puts a point in a cluster that does not hold it.
Bounds boundsOf(uint3 first, uint3 end)
{
    let pixel = 1.0 / float2(pushConstants.frame->sceneSize);
    let corner = sightAt(float2(first.xy) / float2(kClusterGrid.xy) - pixel);
    let opposite = sightAt(float2(end.xy) / float2(kClusterGrid.xy) + pixel);
    let low = min(corner, opposite);
    let high = max(corner, opposite);
    let nearest = clusterSliceStart(first.z) * 0.999;
    // The last slice has no end: far enough.
    let farthest = end.z == kClusterGrid.z ? 1e6 : clusterSliceStart(end.z) * 1.001;
    Bounds bounds;
    bounds.min = float3(min(low * nearest, low * farthest), -farthest);
    bounds.max = float3(max(high * nearest, high * farthest), -nearest);
    return bounds;
}

// False only when the light does not reach the box.
bool touches(ClusterLight light, Bounds bounds)
{
    let nearest = clamp(light.position, bounds.min, bounds.max) - light.position;
    if (dot(nearest, nearest) > light.radius * light.radius)
    {
        return false;
    }
    if (light.cosOuter == kNoCone)
    {
        return true;
    }
    // The cone against the sphere around the box: how far its center is from the side of the cone.
    let radius = 0.5 * length(bounds.max - bounds.min);
    let toCenter = 0.5 * (bounds.min + bounds.max) - light.position;
    let along = dot(toCenter, light.direction);
    let across = sqrt(max(dot(toCenter, toCenter) - along * along, 0.0));
    return along >= -radius && light.cosOuter * across - light.sinOuter * along <= radius;
}

// The lights that touch the block of the group, one bit each: whatever the order of the threads, the lists
// come out in the order of the lights, and the same frame gives the same image.
groupshared uint tBlock[kMaxLights / 32];
groupshared uint tMost;
groupshared uint tOverflowed;
groupshared uint tEntries;

[shader("compute")]
[numthreads(kGroupColumns, kGroupRows, kGroupSlices)]
void csMain(uint3 cluster : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    if (thread < kMaxLights / 32)
    {
        tBlock[thread] = 0;
    }
    if (thread == 0)
    {
        tMost = 0;
        tOverflowed = 0;
        tEntries = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    let first = group * kGroupClusters;
    let block = boundsOf(first, first + kGroupClusters);
    for (uint i = thread; i < pushConstants.lightCount; i += kGroupThreads)
    {
        if (touches(pushConstants.lights[i], block))
        {
            InterlockedOr(tBlock[i / 32], 1u << (i % 32));
        }
    }
    GroupMemoryBarrierWithGroupSync();

    let bounds = boundsOf(cluster, cluster + 1);
    let list = clusterListStart(cluster, pushConstants.maxLights);
    uint count = 0;
    for (uint word = 0; word * 32 < pushConstants.lightCount; ++word)
    {
        for (uint bits = tBlock[word]; bits != 0; bits &= bits - 1)
        {
            let light = pushConstants.lights[word * 32 + firstbitlow(bits)];
            if (!touches(light, bounds))
            {
                continue;
            }
            if (count < pushConstants.maxLights)
            {
                pushConstants.clusters[list + 1 + count] = light.light;
            }
            ++count;
        }
    }
    let kept = min(count, pushConstants.maxLights);
    pushConstants.clusters[list] = kept;
    pushConstants.clusters[list + 1 + kept] = 0; // for llvmpipe (clusterListStart)

    InterlockedMax(tMost, count);
    InterlockedAdd(tOverflowed, count > kept ? 1u : 0u);
    InterlockedAdd(tEntries, kept);
    GroupMemoryBarrierWithGroupSync();
    if (thread == 0)
    {
        InterlockedMax(pushConstants.statistics->most, tMost);
        InterlockedAdd(pushConstants.statistics->overflowed, tOverflowed);
        InterlockedAdd(pushConstants.statistics->entries, tEntries);
    }
}
