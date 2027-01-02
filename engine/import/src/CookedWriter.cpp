// SPDX-License-Identifier: MIT
#include "kay/import/CookedWriter.h"

#include <cstring>
#include <string>

#include <meshoptimizer.h>

#include "kay/assets/CookedRecords.h"
#include "kay/assets/Mesh.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/io/Serialize.h"
#include "kay/scene/Level.h"

namespace kay::import
{
namespace
{

using assets::CookedCollisionSection;
using assets::CookedLevelSection;
using assets::CookedLightmapsSection;
using assets::CookedLightProbesSection;
using assets::CookedMeshSection;
using assets::CookedReflectionsSection;
using assets::CookedSceneSection;
using assets::CookedText;

template <typename Enum>
[[nodiscard]] constexpr u32 id(Enum section)
{
    return static_cast<u32>(section);
}

[[nodiscard]] constexpr usize aligned(usize offset)
{
    return (offset + assets::kCookedAlignment - 1) / assets::kCookedAlignment * assets::kCookedAlignment;
}

// The names of a scene, one after the other.
class Strings
{
public:
    [[nodiscard]] CookedText add(std::string_view text)
    {
        const CookedText place{static_cast<u32>(m_characters.size()), static_cast<u32>(text.size())};
        m_characters += text;
        return place;
    }
    [[nodiscard]] std::span<const char> characters() const { return m_characters; }

private:
    std::string m_characters;
};

} // namespace

void CookedWriter::add(u32 id, usize elementSize, usize elementCount, std::span<const std::byte> bytes)
{
    Section& section = m_sections.emplace_back();
    section.record.id = id;
    section.record.elementSize = static_cast<u32>(elementSize);
    section.record.elementCount = elementCount;
    section.record.size = bytes.size();
    section.bytes.assign(bytes.begin(), bytes.end());
}

std::vector<std::byte> CookedWriter::finish(assets::CookedKind kind, const Hash128& key) const
{
    std::vector<assets::CookedSection> table;
    usize size = aligned(sizeof(assets::CookedHeader) + m_sections.size() * sizeof(assets::CookedSection));
    for (const Section& section : m_sections)
    {
        table.push_back(section.record);
        table.back().offset = size;
        size = aligned(size + section.bytes.size());
    }
    assets::CookedHeader header;
    header.fileSize = size;
    header.kind = static_cast<u32>(kind);
    header.version = assets::cookedVersion(kind);
    header.key = key;
    header.sectionCount = static_cast<u32>(table.size());

    std::vector<std::byte> file(size); // zero between the sections
    if (!table.empty())
    {
        std::memcpy(file.data() + sizeof(header), table.data(), table.size() * sizeof(assets::CookedSection));
    }
    for (usize i = 0; i < m_sections.size(); ++i)
    {
        if (!m_sections[i].bytes.empty())
        {
            std::memcpy(file.data() + table[i].offset, m_sections[i].bytes.data(),
                        m_sections[i].bytes.size());
        }
    }
    std::memcpy(file.data(), &header, sizeof(header));
    header.contentHash = hash64(std::span<const std::byte>(file).subspan(assets::kCookedHashedFrom));
    std::memcpy(file.data(), &header, sizeof(header));
    return file;
}

std::vector<std::byte> writeCookedMesh(const assets::SceneMesh& mesh, const Hash128& key)
{
    KAY_PROFILE_ZONE("Write cooked mesh");
    constexpr usize kVertexSize = sizeof(assets::MeshVertex);
    std::vector<unsigned char> vertices(meshopt_encodeVertexBufferBound(mesh.vertices.size(), kVertexSize));
    vertices.resize(meshopt_encodeVertexBuffer(vertices.data(), vertices.size(), mesh.vertices.data(),
                                               mesh.vertices.size(), kVertexSize));
    std::vector<unsigned char> indices(
        meshopt_encodeIndexBufferBound(mesh.indices.size(), mesh.vertices.size()));
    indices.resize(
        meshopt_encodeIndexBuffer(indices.data(), indices.size(), mesh.indices.data(), mesh.indices.size()));

    std::vector<assets::CookedMeshPart> parts;
    std::vector<assets::CookedMeshLod> lods;
    for (const assets::MeshPart& part : mesh.parts)
    {
        assets::CookedMeshPart& record = parts.emplace_back();
        record.firstIndex = part.firstIndex;
        record.indexCount = part.indexCount;
        record.material = part.material;
        record.closed = part.closed ? 1 : 0;
        record.firstLod = static_cast<u32>(lods.size());
        record.lodCount = part.lodCount;
        record.boundsMin = {part.bounds.min.x, part.bounds.min.y, part.bounds.min.z};
        record.boundsMax = {part.bounds.max.x, part.bounds.max.y, part.bounds.max.z};
        record.uvDensity = part.uvDensity;
        for (u32 i = 0; i < part.lodCount; ++i)
        {
            lods.push_back({part.lods[i].firstIndex, part.lods[i].indexCount, part.lods[i].error});
        }
    }
    CookedWriter writer;
    writer.add(id(CookedMeshSection::Vertices), kVertexSize, mesh.vertices.size(),
               std::as_bytes(std::span(vertices)));
    writer.add(id(CookedMeshSection::Indices), sizeof(u32), mesh.indices.size(),
               std::as_bytes(std::span(indices)));
    writer.add<assets::CookedMeshPart>(id(CookedMeshSection::Parts), parts);
    writer.add<assets::CookedMeshLod>(id(CookedMeshSection::Lods), lods);
    if (!mesh.lightmap.isEmpty())
    {
        KAY_ASSERT_MSG(mesh.lightmap.uvs.size() == mesh.vertices.size(),
                       "a layout on the lightmaps has a uv for each vertex");
        constexpr usize kUvSize = sizeof(mesh.lightmap.uvs.front());
        const assets::CookedLightmapLayout layout{mesh.lightmap.width, mesh.lightmap.height,
                                                  mesh.lightmap.texelsPerUnit};
        std::vector<unsigned char> uvs(meshopt_encodeVertexBufferBound(mesh.lightmap.uvs.size(), kUvSize));
        uvs.resize(meshopt_encodeVertexBuffer(uvs.data(), uvs.size(), mesh.lightmap.uvs.data(),
                                              mesh.lightmap.uvs.size(), kUvSize));
        writer.add<assets::CookedLightmapLayout>(id(CookedMeshSection::Lightmap), std::span(&layout, 1));
        writer.add(id(CookedMeshSection::LightmapUvs), kUvSize, mesh.lightmap.uvs.size(),
                   std::as_bytes(std::span(uvs)));
    }
    return writer.finish(assets::CookedKind::Mesh, key);
}

std::vector<std::byte> writeCookedCollision(const assets::CookedCollision& collision, const Hash128& key)
{
    CookedWriter writer;
    writer.add<u32>(id(CookedCollisionSection::Format), std::span(&collision.format, 1));
    writer.add<std::byte>(id(CookedCollisionSection::Surface), collision.surface);
    writer.add<std::byte>(id(CookedCollisionSection::Solid), collision.solid);
    return writer.finish(assets::CookedKind::Collision, key);
}

std::vector<std::byte> writeCookedLevel(const scene::Level& level, const Hash128& key)
{
    const std::vector<std::byte> block = io::toBinary(level);
    CookedWriter writer;
    writer.add<std::byte>(id(CookedLevelSection::Level), block);
    return writer.finish(assets::CookedKind::Level, key);
}

std::vector<std::byte> writeCookedLightmaps(const assets::Lightmaps& lightmaps, const Hash128& key)
{
    std::vector<assets::CookedLightmapPage> pages;
    for (const assets::LightmapPage& page : lightmaps.pages)
    {
        pages.push_back({page.light, page.direction, page.width, page.height, {}});
    }
    std::vector<assets::CookedLightmapPlace> places;
    for (const assets::LightmapPlace& place : lightmaps.places)
    {
        places.push_back({place.node, place.page, place.x, place.y, place.width, place.height});
    }
    CookedWriter writer;
    writer.add<assets::CookedLightmapPage>(id(CookedLightmapsSection::Pages), pages);
    writer.add<assets::CookedLightmapPlace>(id(CookedLightmapsSection::Places), places);
    return writer.finish(assets::CookedKind::Lightmaps, key);
}

std::vector<std::byte> writeCookedLightProbes(const assets::LightProbes& probes, const Hash128& key)
{
    std::vector<assets::CookedLightProbeGrid> grids;
    for (const assets::LightProbeGrid& grid : probes.grids)
    {
        grids.push_back({{grid.min.x, grid.min.y, grid.min.z},
                         {grid.max.x, grid.max.y, grid.max.z},
                         grid.counts,
                         grid.first,
                         grid.range,
                         0});
    }
    CookedWriter writer;
    writer.add<assets::CookedLightProbeGrid>(id(CookedLightProbesSection::Grids), grids);
    writer.add<assets::LightProbe>(id(CookedLightProbesSection::Probes), probes.probes);
    return writer.finish(assets::CookedKind::LightProbes, key);
}

std::vector<std::byte> writeCookedReflections(const assets::ReflectionProbes& probes, const Hash128& key)
{
    std::vector<assets::CookedReflectionProbe> records;
    for (const assets::ReflectionProbe& probe : probes.probes)
    {
        assets::CookedReflectionProbe& record = records.emplace_back();
        record.image = probe.image;
        record.position = {probe.position.x, probe.position.y, probe.position.z};
        record.center = {probe.center.x, probe.center.y, probe.center.z};
        record.halfSize = {probe.halfSize.x, probe.halfSize.y, probe.halfSize.z};
        record.rotation = {probe.rotation.x, probe.rotation.y, probe.rotation.z, probe.rotation.w};
        record.fade = probe.fade;
        record.luminance = probe.luminance;
        record.side = probe.side;
    }
    CookedWriter writer;
    writer.add<assets::CookedReflectionProbe>(id(CookedReflectionsSection::Probes), records);
    return writer.finish(assets::CookedKind::Reflections, key);
}

std::vector<std::byte> writeCookedScene(const assets::SceneAsset& scene, std::span<const Guid> meshes,
                                        std::span<const Guid> images, const Hash128& key)
{
    KAY_ASSERT_MSG(meshes.size() == scene.meshes.size() && images.size() == scene.images.size(),
                   "writeCookedScene: each mesh and each image needs its Guid");
    Strings strings;
    std::vector<assets::CookedMeshReference> meshRecords;
    for (usize i = 0; i < meshes.size(); ++i)
    {
        const math::Aabb& bounds = scene.meshes[i].bounds;
        meshRecords.push_back({meshes[i],
                               strings.add(scene.meshes[i].name),
                               {bounds.min.x, bounds.min.y, bounds.min.z},
                               {bounds.max.x, bounds.max.y, bounds.max.z}});
    }
    std::vector<assets::CookedReference> imageRecords;
    for (usize i = 0; i < images.size(); ++i)
    {
        imageRecords.push_back({images[i], strings.add(scene.images[i].name), {}});
    }
    std::vector<assets::CookedNode> nodes;
    for (const assets::Node& node : scene.nodes)
    {
        assets::CookedNode& record = nodes.emplace_back();
        record.localTransform = node.localTransform;
        record.worldTransform = node.worldTransform;
        record.name = strings.add(node.name);
        record.parent = node.parent;
        record.mesh = node.mesh;
        record.light = node.light;
        record.mass = node.mass;
    }
    std::vector<assets::CookedMaterial> materials;
    for (const assets::Material& material : scene.materials)
    {
        assets::CookedMaterial& record = materials.emplace_back();
        record.name = strings.add(material.name);
        record.baseColorFactor = material.baseColorFactor;
        record.emissiveFactor = material.emissiveFactor;
        record.emissiveStrength = material.emissiveStrength;
        record.metallicFactor = material.metallicFactor;
        record.roughnessFactor = material.roughnessFactor;
        record.normalScale = material.normalScale;
        record.occlusionStrength = material.occlusionStrength;
        record.alphaCutoff = material.alphaCutoff;
        record.baseColorTexture = material.baseColorTexture;
        record.metallicRoughnessTexture = material.metallicRoughnessTexture;
        record.normalTexture = material.normalTexture;
        record.occlusionTexture = material.occlusionTexture;
        record.emissiveTexture = material.emissiveTexture;
        record.alphaMode = static_cast<u32>(material.alphaMode);
        record.doubleSided = material.doubleSided ? 1 : 0;
        record.surface = strings.add(material.surface);
    }
    std::vector<assets::CookedLight> lights;
    for (const assets::Light& light : scene.lights)
    {
        assets::CookedLight& record = lights.emplace_back();
        record.name = strings.add(light.name);
        record.type = static_cast<u32>(light.type);
        record.color = light.color;
        record.intensity = light.intensity;
        record.range = light.range;
        record.innerConeAngle = light.innerConeAngle;
        record.outerConeAngle = light.outerConeAngle;
        record.castsShadow = light.castsShadow ? 1 : 0;
    }
    std::vector<assets::CookedCell> cells;
    std::vector<assets::CookedPlane> planes;
    for (const assets::Cell& cell : scene.cells)
    {
        assets::CookedCell& record = cells.emplace_back();
        record.name = strings.add(cell.name);
        record.firstPlane = static_cast<u32>(planes.size());
        record.planeCount = static_cast<u32>(cell.planes.size());
        record.boundsMin = {cell.bounds.min.x, cell.bounds.min.y, cell.bounds.min.z};
        record.boundsMax = {cell.bounds.max.x, cell.bounds.max.y, cell.bounds.max.z};
        for (const math::Plane& plane : cell.planes)
        {
            planes.push_back({{plane.normal.x, plane.normal.y, plane.normal.z}, plane.offset});
        }
    }
    std::vector<assets::CookedPortal> portals;
    std::vector<assets::CookedPoint> corners;
    for (const assets::Portal& portal : scene.portals)
    {
        portals.push_back({strings.add(portal.name), portal.cells, static_cast<u32>(corners.size()),
                           static_cast<u32>(portal.corners.size())});
        for (const math::Vec3& corner : portal.corners)
        {
            corners.push_back({{corner.x, corner.y, corner.z}});
        }
    }
    CookedWriter writer;
    writer.add<char>(id(CookedSceneSection::Strings), strings.characters());
    writer.add<assets::CookedNode>(id(CookedSceneSection::Nodes), nodes);
    writer.add<assets::CookedMeshReference>(id(CookedSceneSection::Meshes), meshRecords);
    writer.add<assets::CookedReference>(id(CookedSceneSection::Images), imageRecords);
    writer.add<assets::CookedMaterial>(id(CookedSceneSection::Materials), materials);
    writer.add<assets::CookedLight>(id(CookedSceneSection::Lights), lights);
    writer.add<assets::CookedCell>(id(CookedSceneSection::Cells), cells);
    writer.add<assets::CookedPlane>(id(CookedSceneSection::CellPlanes), planes);
    writer.add<assets::CookedPortal>(id(CookedSceneSection::Portals), portals);
    writer.add<assets::CookedPoint>(id(CookedSceneSection::PortalCorners), corners);
    return writer.finish(assets::CookedKind::Scene, key);
}

} // namespace kay::import
