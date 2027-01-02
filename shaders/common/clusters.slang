// SPDX-License-Identifier: MIT
// The clusters of the lights (render::LightClustersPass): the view divided into kClusterGrid blocks, tiles of
// the image times slices of the distance from the camera, each with the list of the lights that reach it. A
// pixel goes through the lights of its cluster instead of through all of them (Olsson, Billeter and
// Assarsson, "Clustered Deferred and Forward Shading", 2012). `import common.clusters;`, then
// clusterList(pixel, sceneSize, distance, maxLights).
module clusters;

// Columns and rows of tiles, from the top left corner of the image, and slices. Mirrored, with the distances,
// by render::LightClustersPass.
public static const uint3 kClusterGrid = uint3(16, 9, 24);
// Meters along the camera's axis: the first slice goes from the camera to kClusterNear; the others get longer
// by the same factor each, which would bring them to kClusterFar; the last one has no end.
public static const float kClusterNear = 0.5;
public static const float kClusterFar = 100.0;
// How many times the distance doubles in a slice.
static const float kDoublingsPerSlice = log2(kClusterFar / kClusterNear) / float(kClusterGrid.z - 1);

// Where slice `slice` starts, in meters along the camera's axis.
public float clusterSliceStart(uint slice)
{
    return slice == 0 ? 0.0 : kClusterNear * exp2(float(slice - 1) * kDoublingsPerSlice);
}

// The number of a cluster of the grid.
public uint clusterIndex(uint3 cluster)
{
    return cluster.x + kClusterGrid.x * (cluster.y + kClusterGrid.y * cluster.z);
}

// Where the list of a cluster starts in the buffer of the clusters: the number of its lights, at most
// `maxLights`, then each light as an index into the lights of the view, in their order, then a 0. Nobody uses
// the 0, but llvmpipe (Mesa 26.3) reads what comes after the last light, and the light it names: it runs the
// body of a loop once more with all its pixels off, and does not skip the reads that are the same for them all.
// What was in the memory before could be any number, and the light of that number outside all memory.
public uint clusterListStart(uint3 cluster, uint maxLights)
{
    return clusterIndex(cluster) * (maxLights + 2);
}

// The same for the cluster of the point that `pixel` (SV_Position) shows, `distance` meters from the camera
// along its axis, in an image of `sceneSize` pixels.
public uint clusterList(float2 pixel, uint2 sceneSize, float distance, uint maxLights)
{
    let tile = uint2(pixel / float2(sceneSize) * float2(kClusterGrid.xy));
    let slice = distance < kClusterNear ? 0u : 1u + uint(log2(distance / kClusterNear) / kDoublingsPerSlice);
    return clusterListStart(min(uint3(tile, slice), kClusterGrid - 1), maxLights);
}
