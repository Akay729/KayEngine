// SPDX-License-Identifier: MIT
#include "kay/assets/CookedAssets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <string>
#include <utility>

#include <meshoptimizer.h>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/Mesh.h"
#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"

namespace kay::assets
{
namespace
{

// The most bytes that a byte of a compressed section can become: the vertex codec gets to 683, for vertices
// all equal. A count above it is false, and would ask for memory that is not there.
constexpr u64 kMaxExpansion = 1024;

template <typename Enum>
[[nodiscard]] constexpr u32 id(Enum section)
{
    return static_cast<u32>(section);
}

// Logs what is wrong with the content of a cooked file.
std::nullopt_t damaged(std::string_view name, std::string_view what)
{
    logError("Cannot read {}: {}. kay-cook --force makes it again", name, what);
    return std::nullopt;
}

// Whether the elements from `first` on, `count` of them, are inside a list of `size`.
[[nodiscard]] bool isRange(u64 first, u64 count, u64 size)
{
    return first <= size && count <= size - first;
}

[[nodiscard]] bool isIndexOrNone(u32 index, usize size)
{
    return index == kNoIndex || index < size;
}

// The section `id` of `reader`, compressed by meshoptimizer, into `values` with `decode`:
// meshopt_decodeVertexBuffer or meshopt_decodeIndexBuffer.
template <typename T, typename Decode>
[[nodiscard]] bool decodeSection(const CookedReader& reader, CookedMeshSection section,
                                 std::vector<T>& values, const Decode& decode)
{
    const CookedSection* const found = reader.find(id(section));
    if (found == nullptr || found->elementSize != sizeof(T) ||
        found->elementCount > std::numeric_limits<u32>::max() ||
        found->elementCount * sizeof(T) > found->size * kMaxExpansion)
    {
        return false;
    }
    values.resize(static_cast<usize>(found->elementCount));
    const std::span<const std::byte> bytes = reader.bytes(*found);
    return values.empty() || decode(values.data(), values.size(), sizeof(T),
                                    reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size()) == 0;
}

// The layout on the lightmaps of `mesh`, which has its vertices.
[[nodiscard]] bool readLightmap(const CookedReader& reader, SceneMesh& mesh)
{
    const auto layout = reader.records<CookedLightmapLayout>(id(CookedMeshSection::Lightmap));
    if (!layout || layout->size() != 1)
    {
        return false;
    }
    const CookedLightmapLayout& record = layout->front();
    mesh.lightmap.width = record.width;
    mesh.lightmap.height = record.height;
    mesh.lightmap.texelsPerUnit = record.texelsPerUnit;
    return record.width > 0 && record.width <= kMaxLightmapSide && record.height > 0 &&
           record.height <= kMaxLightmapSide && record.texelsPerUnit > 0.0f &&
           std::isfinite(record.texelsPerUnit) &&
           decodeSection(reader, CookedMeshSection::LightmapUvs, mesh.lightmap.uvs,
                         meshopt_decodeVertexBuffer) &&
           mesh.lightmap.uvs.size() == mesh.vertices.size();
}

// The names of a scene.
class Strings
{
public:
    explicit Strings(std::vector<char> characters) : m_characters(std::move(characters)) {}

    [[nodiscard]] bool read(const CookedText& text, std::string& value) const
    {
        if (!isRange(text.offset, text.size, m_characters.size()))
        {
            return false;
        }
        value.assign(m_characters.data() + text.offset, text.size);
        return true;
    }

private:
    std::vector<char> m_characters;
};

[[nodiscard]] bool convertNodes(const std::vector<CookedNode>& records, const Strings& strings,
                                SceneAsset& asset)
{
    asset.nodes.reserve(records.size());
    for (usize i = 0; i < records.size(); ++i)
    {
        const CookedNode& record = records[i];
        Node& node = asset.nodes.emplace_back();
        // Parents come before their children, and that also rules out a node inside itself.
        if (!strings.read(record.name, node.name) || !isIndexOrNone(record.parent, i) ||
            !isIndexOrNone(record.mesh, asset.meshes.size()) ||
            !isIndexOrNone(record.light, asset.lights.size()) || !std::isfinite(record.mass) ||
            record.mass < 0.0f)
        {
            return false;
        }
        node.parent = record.parent;
        node.localTransform = record.localTransform;
        node.worldTransform = record.worldTransform;
        node.mesh = record.mesh;
        node.light = record.light;
        node.mass = record.mass;
    }
    return true;
}

[[nodiscard]] bool convertMaterials(const std::vector<CookedMaterial>& records, const Strings& strings,
                                    SceneAsset& asset)
{
    asset.materials.reserve(records.size());
    for (const CookedMaterial& record : records)
    {
        Material& material = asset.materials.emplace_back();
        const std::array<u32, 5> textures = {record.baseColorTexture, record.metallicRoughnessTexture,
                                             record.normalTexture, record.occlusionTexture,
                                             record.emissiveTexture};
        if (!strings.read(record.name, material.name) || !strings.read(record.surface, material.surface) ||
            record.alphaMode > id(AlphaMode::Blend) ||
            !std::ranges::all_of(textures, [&asset](u32 texture)
                                 { return isIndexOrNone(texture, asset.images.size()); }))
        {
            return false;
        }
        material.baseColorFactor = record.baseColorFactor;
        material.baseColorTexture = record.baseColorTexture;
        material.metallicFactor = record.metallicFactor;
        material.roughnessFactor = record.roughnessFactor;
        material.metallicRoughnessTexture = record.metallicRoughnessTexture;
        material.normalTexture = record.normalTexture;
        material.normalScale = record.normalScale;
        material.occlusionTexture = record.occlusionTexture;
        material.occlusionStrength = record.occlusionStrength;
        material.emissiveFactor = record.emissiveFactor;
        material.emissiveStrength = record.emissiveStrength;
        material.emissiveTexture = record.emissiveTexture;
        material.alphaMode = static_cast<AlphaMode>(record.alphaMode);
        material.alphaCutoff = record.alphaCutoff;
        material.doubleSided = record.doubleSided != 0;
    }
    return true;
}

[[nodiscard]] bool convertLights(const std::vector<CookedLight>& records, const Strings& strings,
                                 SceneAsset& asset)
{
    asset.lights.reserve(records.size());
    for (const CookedLight& record : records)
    {
        Light& light = asset.lights.emplace_back();
        if (!strings.read(record.name, light.name) || record.type > id(LightType::Spot))
        {
            return false;
        }
        light.type = static_cast<LightType>(record.type);
        light.color = record.color;
        light.intensity = record.intensity;
        light.range = record.range;
        light.innerConeAngle = record.innerConeAngle;
        light.outerConeAngle = record.outerConeAngle;
        light.castsShadow = record.castsShadow != 0;
    }
    return true;
}

[[nodiscard]] bool convertCells(const std::vector<CookedCell>& records,
                                const std::vector<CookedPlane>& planes, const Strings& strings,
                                SceneAsset& asset)
{
    asset.cells.reserve(records.size());
    for (const CookedCell& record : records)
    {
        Cell& cell = asset.cells.emplace_back();
        if (!strings.read(record.name, cell.name) ||
            !isRange(record.firstPlane, record.planeCount, planes.size()))
        {
            return false;
        }
        for (const CookedPlane& plane : std::span(planes).subspan(record.firstPlane, record.planeCount))
        {
            cell.planes.push_back(
                math::Plane{math::Vec3(plane.normal[0], plane.normal[1], plane.normal[2]), plane.offset});
        }
        cell.bounds.min = {record.boundsMin[0], record.boundsMin[1], record.boundsMin[2]};
        cell.bounds.max = {record.boundsMax[0], record.boundsMax[1], record.boundsMax[2]};
    }
    return true;
}

// After the cells, which the portals join.
[[nodiscard]] bool convertPortals(const std::vector<CookedPortal>& records,
                                  const std::vector<CookedPoint>& corners, const Strings& strings,
                                  SceneAsset& asset)
{
    asset.portals.reserve(records.size());
    for (const CookedPortal& record : records)
    {
        Portal& portal = asset.portals.emplace_back();
        if (!strings.read(record.name, portal.name) || record.cells[0] >= asset.cells.size() ||
            record.cells[1] >= asset.cells.size() || record.cells[0] == record.cells[1] ||
            record.cornerCount < 3 || !isRange(record.firstCorner, record.cornerCount, corners.size()))
        {
            return false;
        }
        portal.cells = record.cells;
        for (const CookedPoint& corner : std::span(corners).subspan(record.firstCorner, record.cornerCount))
        {
            portal.corners.emplace_back(corner.position[0], corner.position[1], corner.position[2]);
        }
    }
    return true;
}

// The path of the file of an asset in `folder`.
[[nodiscard]] std::string cookedPath(std::string_view folder, const Guid& guid, CookedKind kind)
{
    return std::format("{}/{}", folder, cookedFileName(guid, kind));
}

// How the log calls an asset: its name in the scene, and its file.
[[nodiscard]] std::string describe(std::string_view name, const std::string& path)
{
    return name.empty() ? path : std::format("'{}' ({})", name, path);
}

// What a file needs to know of the scene to become one of its meshes.
struct MeshPlace
{
    std::string path; // of the file
    std::string name;
    u32 firstMaterial = 0;
    usize materialCount = 0; // from the first one on
};

[[nodiscard]] MeshPlace meshPlace(const CookedScene& scene, std::string_view folder, usize index)
{
    const u32 first = scene.firstMaterials.empty() ? 0 : scene.firstMaterials[index];
    return {cookedPath(folder, scene.meshes[index], CookedKind::Mesh), scene.asset.meshes[index].name, first,
            scene.asset.materials.size() - first};
}

[[nodiscard]] std::optional<SceneMesh> readSceneMesh(std::span<const std::byte> file, const MeshPlace& place)
{
    const auto& [path, name, firstMaterial, materialCount] = place;
    std::optional<SceneMesh> mesh = readCookedMesh(file, describe(name, path));
    if (!mesh)
    {
        return std::nullopt;
    }
    for (MeshPart& part : mesh->parts)
    {
        if (!isIndexOrNone(part.material, materialCount))
        {
            return damaged(describe(name, path), "it uses a material that the scene does not have");
        }
        part.material += part.material != kNoIndex ? firstMaterial : 0;
    }
    mesh->name = name;
    return mesh;
}

// The image in the file `path`, called `name` in the scene.
[[nodiscard]] std::optional<SceneImage> readSceneImage(std::span<const std::byte> file,
                                                       const std::string& path, const std::string& name,
                                                       u32 maxImageSize)
{
    std::optional<Image> image = readKtx2(file, describe(name, path), maxImageSize);
    if (!image)
    {
        return std::nullopt;
    }
    return SceneImage{name, std::move(*image)};
}

// Asks `reader` for one file of a scene. `read` turns its bytes into a T, on a thread of the job system, and
// `receive` gets it on the main thread; nullptr when it could not. `startBytes` as in io::ReadRequest.
template <typename T>
void streamFile(io::AsyncReader& reader, std::string path, io::ReadPriority priority,
                std::function<std::optional<T>(std::span<const std::byte>)> read,
                std::function<void(std::shared_ptr<const T>)> receive, u64 startBytes = 0)
{
    // Written by the job, then read by the main thread.
    const auto value = std::make_shared<std::shared_ptr<const T>>();
    io::ReadRequest request;
    request.path = std::move(path);
    request.priority = priority;
    request.startBytes = startBytes;
    request.decode = [value, read = std::move(read)](std::span<const std::byte> bytes)
    {
        std::optional<T> decoded = read(bytes);
        if (decoded)
        {
            *value = std::make_shared<const T>(std::move(*decoded));
        }
        return decoded.has_value();
    };
    request.finished = [value, receive = std::move(receive)](const io::ReadResult& result)
    {
        receive(result.succeeded ? std::move(*value) : nullptr);
    };
    reader.read(std::move(request));
}

} // namespace

std::optional<SceneMesh> readCookedMesh(std::span<const std::byte> file, std::string_view name)
{
    KAY_PROFILE_ZONE("Read cooked mesh");
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Mesh, name);
    if (!reader)
    {
        return std::nullopt; // open has logged why
    }
    SceneMesh mesh;
    if (!decodeSection(*reader, CookedMeshSection::Vertices, mesh.vertices, meshopt_decodeVertexBuffer))
    {
        return damaged(name, "its vertices cannot be decoded");
    }
    if (!decodeSection(*reader, CookedMeshSection::Indices, mesh.indices,
                       [](u32* values, usize count, usize size, const unsigned char* bytes, usize byteCount)
                       {
                           return count % 3 == 0
                                      ? meshopt_decodeIndexBuffer(values, count, size, bytes, byteCount)
                                      : -1;
                       }))
    {
        return damaged(name, "its indices cannot be decoded");
    }
    if (!mesh.indices.empty() && *std::ranges::max_element(mesh.indices) >= mesh.vertices.size())
    {
        return damaged(name, "it has an index past its last vertex");
    }
    const auto parts = reader->records<CookedMeshPart>(id(CookedMeshSection::Parts));
    const auto lods = reader->records<CookedMeshLod>(id(CookedMeshSection::Lods));
    if (!parts || !lods)
    {
        return damaged(name, "its parts cannot be read");
    }
    const auto isTriangles = [&mesh](u32 firstIndex, u32 indexCount)
    {
        return indexCount % 3 == 0 && isRange(firstIndex, indexCount, mesh.indices.size());
    };
    mesh.parts.reserve(parts->size());
    for (const CookedMeshPart& record : *parts)
    {
        if (!isTriangles(record.firstIndex, record.indexCount) || record.lodCount > kMaxMeshLods ||
            !isRange(record.firstLod, record.lodCount, lods->size()))
        {
            return damaged(name, "one of its parts is outside its lists");
        }
        MeshPart& part = mesh.parts.emplace_back();
        part.firstIndex = record.firstIndex;
        part.indexCount = record.indexCount;
        part.material = record.material;
        part.closed = record.closed != 0;
        part.bounds.min = {record.boundsMin[0], record.boundsMin[1], record.boundsMin[2]};
        part.bounds.max = {record.boundsMax[0], record.boundsMax[1], record.boundsMax[2]};
        part.uvDensity = record.uvDensity;
        part.lodCount = record.lodCount;
        for (u32 i = 0; i < record.lodCount; ++i)
        {
            const CookedMeshLod& lod = (*lods)[record.firstLod + i];
            if (!isTriangles(lod.firstIndex, lod.indexCount))
            {
                return damaged(name, "one of its levels of detail is outside its indices");
            }
            part.lods[i] = MeshLod{lod.firstIndex, lod.indexCount, lod.error};
        }
        mesh.bounds.merge(part.bounds);
    }
    if (reader->find(id(CookedMeshSection::Lightmap)) != nullptr && !readLightmap(*reader, mesh))
    {
        return damaged(name, "its layout on the lightmaps cannot be read");
    }
    return mesh;
}

std::optional<CookedCollision> readCookedCollision(std::span<const std::byte> file, std::string_view name)
{
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Collision, name);
    if (!reader)
    {
        return std::nullopt;
    }
    const auto format = reader->records<u32>(id(CookedCollisionSection::Format));
    auto surface = reader->records<std::byte>(id(CookedCollisionSection::Surface));
    auto solid = reader->records<std::byte>(id(CookedCollisionSection::Solid));
    if (!format || format->size() != 1 || !surface || !solid)
    {
        return damaged(name, "its shapes are missing");
    }
    return CookedCollision{format->front(), std::move(*surface), std::move(*solid)};
}

std::optional<CookedScene> readCookedScene(std::span<const std::byte> file, std::string_view name)
{
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Scene, name);
    if (!reader)
    {
        return std::nullopt;
    }
    auto characters = reader->records<char>(id(CookedSceneSection::Strings));
    const auto nodes = reader->records<CookedNode>(id(CookedSceneSection::Nodes));
    const auto meshes = reader->records<CookedMeshReference>(id(CookedSceneSection::Meshes));
    const auto images = reader->records<CookedReference>(id(CookedSceneSection::Images));
    const auto materials = reader->records<CookedMaterial>(id(CookedSceneSection::Materials));
    const auto lights = reader->records<CookedLight>(id(CookedSceneSection::Lights));
    const auto cells = reader->records<CookedCell>(id(CookedSceneSection::Cells));
    const auto planes = reader->records<CookedPlane>(id(CookedSceneSection::CellPlanes));
    const auto portals = reader->records<CookedPortal>(id(CookedSceneSection::Portals));
    const auto corners = reader->records<CookedPoint>(id(CookedSceneSection::PortalCorners));
    if (!characters || !nodes || !meshes || !images || !materials || !lights || !cells || !planes ||
        !portals || !corners)
    {
        return damaged(name, "one of its lists is missing");
    }
    const Strings strings(std::move(*characters));

    CookedScene scene;
    for (const CookedMeshReference& reference : *meshes)
    {
        scene.meshes.push_back(reference.guid);
        SceneMesh& mesh = scene.asset.meshes.emplace_back();
        if (!strings.read(reference.name, mesh.name))
        {
            return damaged(name, "the name of a mesh is outside the file");
        }
        mesh.bounds.min = {reference.boundsMin[0], reference.boundsMin[1], reference.boundsMin[2]};
        mesh.bounds.max = {reference.boundsMax[0], reference.boundsMax[1], reference.boundsMax[2]};
    }
    for (const CookedReference& reference : *images)
    {
        scene.images.push_back(reference.guid);
        if (!strings.read(reference.name, scene.asset.images.emplace_back().name))
        {
            return damaged(name, "the name of an image is outside the file");
        }
    }
    // The lights before the nodes and the images before the materials, which refer to them.
    if (!convertLights(*lights, strings, scene.asset))
    {
        return damaged(name, "one of its lights makes no sense");
    }
    if (!convertMaterials(*materials, strings, scene.asset))
    {
        return damaged(name, "one of its materials makes no sense");
    }
    if (!convertNodes(*nodes, strings, scene.asset))
    {
        return damaged(name, "one of its nodes refers to something that is not there");
    }
    if (!convertCells(*cells, *planes, strings, scene.asset) ||
        !convertPortals(*portals, *corners, strings, scene.asset))
    {
        return damaged(name, "one of its cells or portals makes no sense");
    }
    return scene;
}

std::vector<Guid> cookedMeshGuids(const Guid& scene, std::span<const SceneMesh> meshes)
{
    std::vector<Guid> guids;
    guids.reserve(meshes.size());
    std::map<std::string_view, u32> counts;
    for (const SceneMesh& mesh : meshes)
    {
        const u32 count = ++counts[mesh.name];
        guids.push_back(
            derivedGuid(scene, "mesh", count == 1 ? mesh.name : std::format("{}#{}", mesh.name, count)));
    }
    return guids;
}

std::optional<CookedScene> openCookedScene(const io::FileSystem& files, std::string_view folder,
                                           const Guid& guid)
{
    const std::string path = cookedPath(folder, guid, CookedKind::Scene);
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    if (!file)
    {
        return std::nullopt; // readFile has logged why
    }
    return readCookedScene(*file, path);
}

void streamCookedScene(io::AsyncReader& reader, std::string_view folder, const CookedScene& scene,
                       CookedSceneReceiver receiver, u32 maxImageSize)
{
    const auto shared = std::make_shared<const CookedSceneReceiver>(std::move(receiver));
    for (u32 i = 0; i < scene.meshes.size(); ++i)
    {
        MeshPlace place = meshPlace(scene, folder, i);
        std::string path = place.path;
        streamFile<SceneMesh>(
            reader, std::move(path), io::ReadPriority::High,
            [place = std::move(place)](std::span<const std::byte> bytes)
            { return readSceneMesh(bytes, place); },
            [shared, i](std::shared_ptr<const SceneMesh> mesh) { shared->mesh(i, std::move(mesh)); });
    }
    for (u32 i = 0; i < scene.images.size() && shared->image; ++i)
    {
        streamCookedImage(
            reader, folder, scene.images[i], scene.asset.images[i].name,
            [shared, i](std::shared_ptr<const SceneImage> image) { shared->image(i, std::move(image)); },
            maxImageSize);
    }
}

void streamCookedImage(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                       const std::string& name,
                       std::function<void(std::shared_ptr<const SceneImage>)> receive, u32 maxImageSize)
{
    const std::string path = cookedPath(folder, guid, CookedKind::Image);
    streamFile<SceneImage>(
        reader, path, io::ReadPriority::Normal, [path, name, maxImageSize](std::span<const std::byte> bytes)
        { return readSceneImage(bytes, path, name, maxImageSize); }, std::move(receive));
}

void streamCookedImageStart(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                            const std::string& name,
                            std::function<void(std::shared_ptr<const CookedImageStart>)> receive)
{
    // 128 x 128 in BC7 and the smaller ones are 22 KiB before the compression, and the rest less than one.
    constexpr u64 kStartBytes = 32 * 1024;
    const std::string path = cookedPath(folder, guid, CookedKind::Image);
    streamFile<CookedImageStart>(
        reader, path, io::ReadPriority::Normal,
        [path, name](std::span<const std::byte> bytes) -> std::optional<CookedImageStart>
        {
            const std::string description = describe(name, path);
            std::optional<Ktx2Layout> layout = readKtx2Layout(bytes, description);
            if (!layout)
            {
                return std::nullopt;
            }
            u32 level = 0;
            while (level + 1 < layout->ends.size() &&
                   (std::max(layout->width >> level, layout->height >> level) > kImageStartSide ||
                    layout->ends[level] > bytes.size()))
            {
                ++level;
            }
            std::optional<Image> image = readKtx2Levels(bytes, description, level);
            if (!image)
            {
                return std::nullopt;
            }
            return CookedImageStart{std::move(*layout), level, SceneImage{name, std::move(*image)}};
        },
        std::move(receive), kStartBytes);
}

void streamCookedImageLevels(io::AsyncReader& reader, std::string_view folder, const Guid& guid,
                             const std::string& name, const Ktx2Layout& layout, u32 level,
                             std::function<void(std::shared_ptr<const SceneImage>)> receive)
{
    KAY_ASSERT_MSG(level < layout.ends.size(), "streamCookedImageLevels: the image has no such level");
    const std::string path = cookedPath(folder, guid, CookedKind::Image);
    streamFile<SceneImage>(
        reader, path, io::ReadPriority::Normal,
        [path, name, layout, level](std::span<const std::byte> bytes) -> std::optional<SceneImage>
        {
            const std::string description = describe(name, path);
            const std::optional<Ktx2Layout> now = readKtx2Layout(bytes, description);
            if (!now)
            {
                return std::nullopt;
            }
            if (*now != layout)
            {
                logWarn("{} has changed since its start was read", description);
                return std::nullopt;
            }
            std::optional<Image> image = readKtx2Levels(bytes, description, level);
            if (!image)
            {
                return std::nullopt;
            }
            return SceneImage{name, std::move(*image)};
        },
        std::move(receive), layout.ends[level]);
}

bool streamCookedLightProbes(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                             const Guid& level,
                             std::function<void(std::shared_ptr<const LightProbes>)> receive)
{
    const std::string path = cookedPath(folder, cookedLightProbesGuid(level), CookedKind::LightProbes);
    if (!files.info(path))
    {
        return false; // nobody has run kay-bake for it
    }
    streamFile<LightProbes>(
        reader, path, io::ReadPriority::High, [path](std::span<const std::byte> bytes)
        { return readCookedLightProbes(bytes, path); }, std::move(receive));
    return true;
}

std::optional<SceneAsset> loadCookedScene(const io::FileSystem& files, std::string_view folder,
                                          const Guid& guid, JobSystem* jobs, u32 maxImageSize)
{
    std::optional<CookedScene> scene = openCookedScene(files, folder, guid);
    if (!scene)
    {
        return std::nullopt; // logged
    }
    return loadCookedParts(files, folder, std::move(*scene), cookedPath(folder, guid, CookedKind::Scene),
                           jobs, maxImageSize);
}

std::optional<SceneAsset> loadCookedParts(const io::FileSystem& files, std::string_view folder,
                                          CookedScene scene, std::string_view name, JobSystem* jobs,
                                          u32 maxImageSize)
{
    KAY_PROFILE_ZONE("Load cooked scene");
    const Stopwatch stopwatch;
    SceneAsset& asset = scene.asset;

    // One job for each file, meshes and images together.
    const auto meshCount = static_cast<u32>(asset.meshes.size());
    const auto count = static_cast<u32>(asset.meshes.size() + asset.images.size());
    std::atomic<bool> complete = true;
    std::atomic<u64> bytesRead = 0; // of the meshes and the images
    const auto loadRange = [&](u32 begin, u32 end, u32)
    {
        for (u32 i = begin; i < end; ++i)
        {
            const bool isMesh = i < meshCount;
            const std::string partPath =
                isMesh ? cookedPath(folder, scene.meshes[i], CookedKind::Mesh)
                       : cookedPath(folder, scene.images[i - meshCount], CookedKind::Image);
            const std::optional<std::vector<std::byte>> bytes = files.readFile(partPath);
            if (!bytes)
            {
                complete = false;
                continue;
            }
            bytesRead += bytes->size();
            if (isMesh)
            {
                std::optional<SceneMesh> mesh = readSceneMesh(*bytes, meshPlace(scene, folder, i));
                if (!mesh)
                {
                    complete = false;
                    continue;
                }
                asset.meshes[i] = std::move(*mesh);
            }
            else
            {
                SceneImage& target = asset.images[i - meshCount];
                std::optional<SceneImage> image = readSceneImage(*bytes, partPath, target.name, maxImageSize);
                if (!image)
                {
                    complete = false;
                    continue;
                }
                target = std::move(*image);
            }
        }
    };
    if (jobs != nullptr && count > 1)
    {
        jobs->parallelFor(count, 1, loadRange);
    }
    else
    {
        loadRange(0, count, 0);
    }
    if (!complete)
    {
        logError("Cannot load the scene {}: some of its files cannot be read", name);
        return std::nullopt;
    }

    usize triangles = 0;
    for (const SceneMesh& mesh : asset.meshes)
    {
        for (const MeshPart& part : mesh.parts)
        {
            triangles += part.indexCount / 3;
        }
    }
    logInfo(
        "Loaded {} in {:.1f} ms, {:.1f} MiB: {} nodes, {} meshes ({} triangles), {} materials, {} images, {} "
        "lights",
        name, stopwatch.elapsedMilliseconds(), static_cast<f64>(bytesRead.load()) / (1024.0 * 1024.0),
        asset.nodes.size(), asset.meshes.size(), triangles, asset.materials.size(), asset.images.size(),
        asset.lights.size());
    return std::move(scene.asset);
}

std::optional<Image> loadCookedImage(const io::FileSystem& files, std::string_view folder, const Guid& guid,
                                     u32 maxImageSize)
{
    const std::string path = cookedPath(folder, guid, CookedKind::Image);
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    if (!file)
    {
        return std::nullopt;
    }
    return readKtx2(*file, path, maxImageSize);
}

} // namespace kay::assets
