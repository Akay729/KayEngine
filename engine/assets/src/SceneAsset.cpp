// SPDX-License-Identifier: MIT
#include "kay/assets/SceneAsset.h"

#include <array>
#include <span>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::assets
{

void computeBounds(SceneMesh& mesh)
{
    mesh.bounds = {};
    for (MeshPart& part : mesh.parts)
    {
        KAY_ASSERT_MSG(usize{part.firstIndex} + part.indexCount <= mesh.indices.size(),
                       "computeBounds: the part has indices past the end of the mesh's");
        part.bounds = {};
        for (const u32 index : std::span(mesh.indices).subspan(part.firstIndex, part.indexCount))
        {
            KAY_ASSERT_MSG(index < mesh.vertices.size(), "computeBounds: an index is past the last vertex");
            const std::array<f32, 3>& position = mesh.vertices[index].position;
            part.bounds.expand(math::Vec3(position[0], position[1], position[2]));
        }
        mesh.bounds.merge(part.bounds);
    }
}

u64 systemMemoryBytes(const SceneAsset& asset)
{
    u64 bytes = heapBytes(asset.nodes) + heapBytes(asset.meshes) + heapBytes(asset.materials) +
                heapBytes(asset.images) + heapBytes(asset.lights) + heapBytes(asset.cells) +
                heapBytes(asset.portals);
    for (const Node& node : asset.nodes)
    {
        bytes += heapBytes(node.name);
    }
    for (const SceneMesh& mesh : asset.meshes)
    {
        bytes += heapBytes(mesh.name) + heapBytes(mesh.vertices) + heapBytes(mesh.indices) +
                 heapBytes(mesh.parts) + heapBytes(mesh.collision.positions) +
                 heapBytes(mesh.collision.indices) + heapBytes(mesh.lightmap.uvs) + heapBytes(mesh.secondUvs);
    }
    for (const Material& material : asset.materials)
    {
        bytes += heapBytes(material.name) + heapBytes(material.surface);
    }
    for (const SceneImage& image : asset.images)
    {
        bytes += heapBytes(image.name) + heapBytes(image.image.levels) + heapBytes(image.image.pixels);
    }
    for (const Light& light : asset.lights)
    {
        bytes += heapBytes(light.name);
    }
    for (const Cell& cell : asset.cells)
    {
        bytes += heapBytes(cell.name) + heapBytes(cell.planes);
    }
    for (const Portal& portal : asset.portals)
    {
        bytes += heapBytes(portal.name) + heapBytes(portal.corners);
    }
    return bytes;
}

} // namespace kay::assets
