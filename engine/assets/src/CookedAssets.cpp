// SPDX-License-Identifier: MIT
#include "kay/assets/CookedAssets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <utility>

#include <meshoptimizer.h>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/assets/Mesh.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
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
            !isIndexOrNone(record.light, asset.lights.size()))
        {
            return false;
        }
        node.parent = record.parent;
        node.localTransform = record.localTransform;
        node.worldTransform = record.worldTransform;
        node.mesh = record.mesh;
        node.light = record.light;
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
        if (!strings.read(record.name, material.name) || record.alphaMode > id(AlphaMode::Blend) ||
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
    return mesh;
}

std::optional<Image> readCookedImage(std::span<const std::byte> file, std::string_view name)
{
    KAY_PROFILE_ZONE("Read cooked image");
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Image, name);
    if (!reader)
    {
        return std::nullopt;
    }
    const auto info = reader->records<CookedImageInfo>(id(CookedImageSection::Info));
    if (!info || info->size() != 1)
    {
        return damaged(name, "its size cannot be read");
    }
    const CookedImageInfo& record = info->front();
    if (record.width == 0 || record.height == 0 || record.width > kMaxCookedImageSize ||
        record.height > kMaxCookedImageSize || record.levelCount == 0 ||
        record.levelCount > mipLevelCount(record.width, record.height) ||
        record.colorSpace > id(ColorSpace::Linear))
    {
        return damaged(name, "its size or its levels make no sense");
    }
    Image image;
    image.width = record.width;
    image.height = record.height;
    image.colorSpace = static_cast<ColorSpace>(record.colorSpace);
    u64 offset = 0;
    for (u32 level = 0; level < record.levelCount; ++level)
    {
        const u32 width = std::max(1u, record.width >> level);
        const u32 height = std::max(1u, record.height >> level);
        const u64 size = u64{width} * height * kImageBytesPerPixel;
        image.levels.push_back(ImageLevel{width, height, offset, size});
        offset += size;
    }
    std::optional<std::vector<std::byte>> pixels = reader->records<std::byte>(id(CookedImageSection::Pixels));
    if (!pixels || pixels->size() != offset)
    {
        return damaged(name, "its pixels do not match its size");
    }
    image.pixels = std::move(*pixels);
    return image;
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
    const auto meshes = reader->records<CookedReference>(id(CookedSceneSection::Meshes));
    const auto images = reader->records<CookedReference>(id(CookedSceneSection::Images));
    const auto materials = reader->records<CookedMaterial>(id(CookedSceneSection::Materials));
    const auto lights = reader->records<CookedLight>(id(CookedSceneSection::Lights));
    if (!characters || !nodes || !meshes || !images || !materials || !lights)
    {
        return damaged(name, "one of its lists is missing");
    }
    const Strings strings(std::move(*characters));

    CookedScene scene;
    for (const CookedReference& reference : *meshes)
    {
        scene.meshes.push_back(reference.guid);
        if (!strings.read(reference.name, scene.asset.meshes.emplace_back().name))
        {
            return damaged(name, "the name of a mesh is outside the file");
        }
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
    return scene;
}

std::optional<SceneAsset> loadCookedScene(const io::FileSystem& files, std::string_view folder,
                                          const Guid& guid, JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Load cooked scene");
    const Stopwatch stopwatch;
    const std::string path = cookedPath(folder, guid, CookedKind::Scene);
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    if (!file)
    {
        return std::nullopt; // readFile has logged why
    }
    std::optional<CookedScene> scene = readCookedScene(*file, path);
    if (!scene)
    {
        return std::nullopt;
    }
    SceneAsset& asset = scene->asset;

    // One job for each file, meshes and images together.
    const auto meshCount = static_cast<u32>(asset.meshes.size());
    const auto count = static_cast<u32>(asset.meshes.size() + asset.images.size());
    std::atomic<bool> complete = true;
    std::atomic<u64> bytesRead = file->size();
    const auto loadRange = [&](u32 begin, u32 end, u32)
    {
        for (u32 i = begin; i < end; ++i)
        {
            const bool isMesh = i < meshCount;
            const Guid& part = isMesh ? scene->meshes[i] : scene->images[i - meshCount];
            const std::string partPath =
                cookedPath(folder, part, isMesh ? CookedKind::Mesh : CookedKind::Image);
            const std::optional<std::vector<std::byte>> bytes = files.readFile(partPath);
            if (!bytes)
            {
                complete = false;
                continue;
            }
            bytesRead += bytes->size();
            if (isMesh)
            {
                std::string& name = asset.meshes[i].name;
                std::optional<SceneMesh> mesh = readCookedMesh(*bytes, describe(name, partPath));
                if (!mesh)
                {
                    complete = false;
                    continue;
                }
                mesh->name = std::move(name);
                asset.meshes[i] = std::move(*mesh);
            }
            else
            {
                SceneImage& target = asset.images[i - meshCount];
                std::optional<Image> image = readCookedImage(*bytes, describe(target.name, partPath));
                if (!image)
                {
                    complete = false;
                    continue;
                }
                target.image = std::move(*image);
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
        logError("Cannot load the scene {}: some of its files cannot be read", path);
        return std::nullopt;
    }

    usize triangles = 0;
    for (const SceneMesh& mesh : asset.meshes)
    {
        for (const MeshPart& part : mesh.parts)
        {
            if (!isIndexOrNone(part.material, asset.materials.size()))
            {
                return damaged(path,
                               std::format("the mesh '{}' uses a material that is not there", mesh.name));
            }
            triangles += part.indexCount / 3;
        }
    }
    logInfo(
        "Loaded {} in {:.1f} ms, {:.1f} MiB: {} nodes, {} meshes ({} triangles), {} materials, {} images, {} "
        "lights",
        path, stopwatch.elapsedMilliseconds(), static_cast<f64>(bytesRead.load()) / (1024.0 * 1024.0),
        asset.nodes.size(), asset.meshes.size(), triangles, asset.materials.size(), asset.images.size(),
        asset.lights.size());
    return std::move(scene->asset);
}

std::optional<Image> loadCookedImage(const io::FileSystem& files, std::string_view folder, const Guid& guid)
{
    const std::string path = cookedPath(folder, guid, CookedKind::Image);
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    if (!file)
    {
        return std::nullopt;
    }
    return readCookedImage(*file, path);
}

} // namespace kay::assets
