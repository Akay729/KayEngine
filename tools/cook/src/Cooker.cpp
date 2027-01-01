// SPDX-License-Identifier: MIT
#include "Cooker.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "AssetMeta.h"
#include "FolderLock.h"
#include "SceneSettings.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/audio/SoundBank.h"
#include "kay/audio/SoundData.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/import/CollisionBuilder.h"
#include "kay/import/CookedWriter.h"
#include "kay/import/Gltf.h"
#include "kay/import/ImageFile.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/LightmapFile.h"
#include "kay/import/LightmapUnwrap.h"
#include "kay/import/LightsFile.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/import/TextureBuilder.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Package.h"
#include "kay/io/PackageWriter.h"
#include "kay/io/Serialize.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/Surface.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace kay::cook
{
namespace
{

using assets::CookedFileEntry;
using assets::CookedIndex;
using assets::CookedKind;
using assets::CookedSource;

// Goes up when the cooker makes something else of the same source, a better order of the triangles for
// example: then everything is cooked again. The formats of the files have versions of their own
// (assets::cookedVersion).
constexpr u32 kCookerVersion = 4;
// The same, for the shapes of the collisions alone (import::buildCollision).
constexpr u32 kCollisionBuilderVersion = 2;

constexpr std::string_view kContent = "content:/";
constexpr std::string_view kCooked = "cooked:/";

// A source found in the content folder.
struct Source
{
    std::string path; // inside the content folder
    CookedKind kind = CookedKind::Scene;
};

// A file that the engine reads as it is.
struct DataFile
{
    std::string path; // inside the content folder
    std::vector<std::byte> bytes;
};

// What a source is made of, for its key.
struct SourceFiles
{
    std::string path;
    std::vector<std::string> dependencies;
};

// The source of a level.
struct LevelSource
{
    std::string text;
    std::optional<scene::Level> level; // nullopt, logged, when the text is not one
};

// What the levels ask of the layouts of the meshes, by the Guid of the mesh.
using LightmapNeeds = std::map<Guid, scene::LightmapNeed>;

[[nodiscard]] std::string contentPath(std::string_view path)
{
    return std::format("{}{}", kContent, path);
}

[[nodiscard]] std::string cookedPath(const Guid& guid, CookedKind kind)
{
    return std::format("{}{}", kCooked, assets::cookedFileName(guid, kind));
}

// ".png" for "Wall.PNG"; empty without one.
[[nodiscard]] std::string extensionOf(std::string_view name)
{
    const usize dot = name.rfind('.');
    std::string extension(dot != std::string_view::npos ? name.substr(dot) : std::string_view{});
    std::ranges::transform(extension, extension.begin(),
                           [](char character)
                           {
                               return character >= 'A' && character <= 'Z'
                                          ? static_cast<char>(character + ('a' - 'A'))
                                          : character;
                           });
    return extension;
}

// Of the files that audio::decodeSound reads.
[[nodiscard]] bool isSoundExtension(std::string_view extension)
{
    return extension == ".wav" || extension == ".ogg";
}

// The kind of source that `name` is, by its extension; nullopt for the other files.
[[nodiscard]] std::optional<CookedKind> sourceKind(std::string_view name)
{
    if (name.ends_with(scene::kLevelFileSuffix))
    {
        return CookedKind::Level;
    }
    if (name.ends_with(import::kLightsFileSuffix))
    {
        return std::nullopt; // the lights that a program has saved for the scene beside it
    }
    const std::string extension = extensionOf(name);
    if (extension == ".gltf" || extension == ".glb")
    {
        return CookedKind::Scene;
    }
    if (extension == ".png" || extension == ".jpg" || extension == ".jpeg")
    {
        return CookedKind::Image;
    }
    return std::nullopt;
}

// Adds the sources and the paths of the data files of `folder`, a path inside the content folder that is
// empty or ends with "/", and of its folders.
[[nodiscard]] bool findSources(const io::FileSystem& files, const std::string& folder,
                               std::vector<Source>& sources, std::vector<std::string>& data)
{
    const std::optional<std::vector<io::DirectoryEntry>> entries = files.listDirectory(contentPath(folder));
    if (!entries)
    {
        return false; // listDirectory has logged why
    }
    for (const io::DirectoryEntry& entry : *entries)
    {
        if (entry.name.starts_with('.'))
        {
            continue;
        }
        std::string path = folder + entry.name;
        if (entry.isDirectory)
        {
            if (!findSources(files, path + "/", sources, data))
            {
                return false;
            }
        }
        else if (const std::optional<CookedKind> kind = sourceKind(entry.name))
        {
            sources.push_back({std::move(path), *kind});
        }
        else if (const std::string extension = extensionOf(entry.name);
                 extension == ".json" || isSoundExtension(extension))
        {
            data.push_back(std::move(path));
        }
    }
    return true;
}

// How long the sounds last, in frames, by their logical paths: those that the engine can play.
using SoundLengths = std::map<std::string, u64, std::less<>>;

// Whether the engine can play the events of `text`, the file at `path`: what they say, that their sounds are
// there, and that one which stays in memory is not too long for it. Logs why it cannot.
[[nodiscard]] bool isSoundBankValid(const io::FileSystem& files, const SoundLengths& lengths,
                                    std::string_view text, std::string_view path)
{
    const std::optional<std::vector<audio::SoundEventDesc>> events =
        audio::parseSoundBank(text, contentPath(path));
    bool valid = events.has_value();
    for (const audio::SoundEventDesc& event : events.value_or(std::vector<audio::SoundEventDesc>{}))
    {
        for (const std::string& sound : event.sounds)
        {
            if (!files.info(sound))
            {
                logError("Cook: in {}, '{}' wants {}, which is not there", path, event.name, sound);
                valid = false;
            }
            // One that is not among the lengths is wrong in itself, and has been logged at its turn.
            else if (const auto length = lengths.find(sound);
                     !event.streams && length != lengths.end() &&
                     length->second > u64{audio::kMaxSoundSeconds} * audio::kSampleRate)
            {
                logError("Cook: in {}, {} of '{}' is longer than {} s: it needs \"streams\": true", path,
                         sound, event.name, audio::kMaxSoundSeconds);
                valid = false;
            }
        }
    }
    return valid;
}

// Whether the engine can read `file`, which is not a sound; logs why it cannot.
[[nodiscard]] bool isTextValid(const io::FileSystem& files, const SoundLengths& lengths, const DataFile& file)
{
    const std::string_view text(reinterpret_cast<const char*>(file.bytes.data()), file.bytes.size());
    if (file.path.ends_with(audio::kSoundBankSuffix))
    {
        return isSoundBankValid(files, lengths, text, file.path);
    }
    return io::Json::parse(text, file.path).has_value();
}

// The files at `paths` that can go into the package; the others are logged and added to `failed`.
[[nodiscard]] std::vector<DataFile> readData(const io::FileSystem& files,
                                             const std::vector<std::string>& paths, u32& failed)
{
    std::vector<DataFile> data;
    // The sounds first: the events are checked against them.
    SoundLengths lengths;
    for (const std::string& path : paths)
    {
        std::optional<std::vector<std::byte>> bytes = files.readFile(contentPath(path));
        bool valid = bytes.has_value();
        if (valid && isSoundExtension(extensionOf(path)))
        {
            const std::optional<u64> length = audio::checkSound(*bytes, path);
            valid = length.has_value();
            lengths.emplace(contentPath(path), length.value_or(0));
        }
        if (!valid)
        {
            ++failed; // already logged why, here and below
            continue;
        }
        data.push_back({path, std::move(*bytes)});
    }
    const auto left = std::ranges::remove_if(
        data, [&](const DataFile& file)
        { return !isSoundExtension(extensionOf(file.path)) && !isTextValid(files, lengths, file); });
    failed += static_cast<u32>(left.size());
    data.erase(left.begin(), left.end());
    return data;
}

// The levels among `sources`, by their paths.
[[nodiscard]] std::map<std::string, LevelSource> readLevels(const io::FileSystem& files,
                                                            std::span<const Source> sources)
{
    std::map<std::string, LevelSource> levels;
    for (const Source& source : sources)
    {
        if (source.kind != CookedKind::Level)
        {
            continue;
        }
        LevelSource& read = levels[source.path];
        if (std::optional<std::string> text = files.readText(contentPath(source.path)))
        {
            read.text = std::move(*text);
            read.level = scene::levelFromText(read.text, source.path);
        }
    }
    return levels;
}

// For each model that a level names, what the levels that name it ask of their meshes: those of the model,
// and those of the others that are with it.
[[nodiscard]] std::map<Guid, LightmapNeeds> lightmapNeeds(const std::map<std::string, LevelSource>& levels)
{
    std::map<Guid, LightmapNeeds> needs;
    for (const auto& [path, source] : levels)
    {
        if (!source.level)
        {
            continue;
        }
        for (const scene::LevelModel& model : source.level->models)
        {
            scene::addLightmapNeeds(*source.level, needs[model.guid]);
        }
    }
    return needs;
}

void addNeed(Hasher& hasher, const scene::LightmapNeed& need)
{
    hasher.add(import::kLightmapUnwrapVersion);
    hasher.add(need.texelsPerUnit);
    hasher.add(need.maxSide);
}

// Of everything that a cooked source comes from. nullopt when one of the files is not there or cannot be
// read.
[[nodiscard]] std::optional<Hash128> sourceKey(const io::FileSystem& files, const SourceFiles& source,
                                               const AssetMeta& meta, const LightmapNeeds& needs)
{
    KAY_PROFILE_ZONE("Hash source");
    Hasher hasher;
    hasher.add("source");
    hasher.add(kCookerVersion);
    for (const CookedKind kind : assets::kCookedKinds)
    {
        hasher.add(assets::cookedVersion(kind));
    }
    hasher.add(kCollisionBuilderVersion);
    hasher.add(physics::CollisionShape::formatVersion());
    hasher.add(assets::kMaxImageSize);
    hasher.add(assets::kMaxCompressedImageSize);
    addTo(hasher, meta);
    for (const auto& [mesh, need] : needs)
    {
        hasher.add(toString(mesh));
        addNeed(hasher, need);
    }
    const auto addFile = [&](const std::string& path)
    {
        const std::string fullPath = contentPath(path);
        if (!files.info(fullPath))
        {
            return false;
        }
        const std::optional<std::vector<std::byte>> bytes = files.readFile(fullPath);
        if (!bytes)
        {
            return false;
        }
        hasher.add(path);
        hasher.addBytes(*bytes);
        return true;
    };
    if (!addFile(source.path) || !std::ranges::all_of(source.dependencies, addFile))
    {
        return std::nullopt;
    }
    return hasher.finish();
}

// Of a level: its text, the models whose meshes it names, and the file of its lightmaps and of its probes,
// which can be empty.
[[nodiscard]] Hash128 levelKey(std::string_view text, const AssetMeta& meta,
                               std::span<const CookedSource* const> models,
                               std::span<const std::byte> lightmaps)
{
    Hasher hasher;
    hasher.add("level");
    hasher.add(assets::cookedVersion(CookedKind::Level));
    hasher.add(assets::cookedVersion(CookedKind::Lightmaps));
    hasher.add(assets::cookedVersion(CookedKind::LightProbes));
    hasher.add(assets::cookedVersion(CookedKind::Reflections));
    hasher.addBytes(lightmaps);
    hasher.add(io::descriptionHash(typeOf<scene::Level>()));
    addTo(hasher, meta);
    hasher.add(text);
    for (const CookedSource* const model : models)
    {
        hasher.add(model->key);
    }
    return hasher.finish();
}

// Of a mesh as the source has it, with what the levels ask of its layout on the lightmaps, if they do.
[[nodiscard]] Hash128 meshKey(const assets::SceneMesh& mesh, const import::MeshOptimizerOptions& options,
                              const scene::LightmapNeed* lightmap)
{
    Hasher hasher;
    hasher.add("mesh");
    hasher.add(kCookerVersion);
    hasher.add(u32{options.levelsOfDetail});
    hasher.add(u32{options.closedParts});
    hasher.addBytes(std::as_bytes(std::span(mesh.vertices)));
    hasher.addBytes(std::as_bytes(std::span(mesh.indices)));
    for (const assets::MeshPart& part : mesh.parts)
    {
        hasher.add(part.firstIndex);
        hasher.add(part.indexCount);
        hasher.add(part.material);
    }
    if (lightmap != nullptr)
    {
        addNeed(hasher, *lightmap);
        hasher.addBytes(std::as_bytes(std::span(mesh.secondUvs)));
    }
    return hasher.finish();
}

// Of the shapes of a mesh as the source has it. Its materials only say what its parts are made of.
[[nodiscard]] Hash128 collisionKey(const assets::SceneMesh& mesh, f32 scale,
                                   std::span<const physics::SurfaceId> surfaces)
{
    Hasher hasher;
    hasher.add("collision");
    hasher.add(kCollisionBuilderVersion);
    hasher.add(physics::CollisionShape::formatVersion());
    hasher.add(scale);
    hasher.addBytes(std::as_bytes(std::span(mesh.vertices)));
    hasher.addBytes(std::as_bytes(std::span(mesh.indices)));
    hasher.addBytes(std::as_bytes(std::span(mesh.collision.positions)));
    hasher.addBytes(std::as_bytes(std::span(mesh.collision.indices)));
    for (usize i = 0; i < mesh.parts.size(); ++i)
    {
        hasher.add(mesh.parts[i].firstIndex);
        hasher.add(mesh.parts[i].indexCount);
        hasher.add(static_cast<u32>(surfaces[i]));
    }
    return hasher.finish();
}

// Of an image as its file has it.
[[nodiscard]] Hash128 imageKey(std::span<const std::byte> encoded, const import::TextureOptions& options)
{
    Hasher hasher;
    hasher.add("image");
    hasher.add(kCookerVersion);
    hasher.add(assets::cookedVersion(CookedKind::Image));
    hasher.add(assets::kMaxImageSize);
    hasher.add(assets::kMaxCompressedImageSize);
    addTo(hasher, options);
    hasher.addBytes(encoded);
    return hasher.finish();
}

// Gives each image of a scene a name of its own, for the Guids: a name that comes back has its number after
// it, as for the meshes (assets::cookedMeshGuids).
class UniqueNames
{
public:
    [[nodiscard]] std::string next(const std::string& name)
    {
        const u32 count = ++m_counts[name];
        return count == 1 ? name : std::format("{}#{}", name, count);
    }

private:
    std::map<std::string, u32> m_counts;
};

class Cooker
{
public:
    // `lightmaps` must live as long as the cooker.
    Cooker(const io::FileSystem& files, JobSystem& jobs, bool force,
           const std::map<Guid, LightmapNeeds>& lightmaps)
        : m_files(files), m_jobs(jobs), m_force(force), m_lightmaps(lightmaps)
    {
    }

    // Cooks a source into `cooked`, or finds it up to date in `previous`, the same source in the index, if it
    // was there. False, logged, when it cannot be cooked: then `cooked` has at least the dependencies that
    // are known.
    [[nodiscard]] bool cook(const Source& source, const AssetMeta& meta, const CookedSource* previous,
                            CookedSource& cooked)
    {
        if (!m_force && previous != nullptr && isUpToDate(source, meta, *previous))
        {
            ++m_upToDate;
            cooked = *previous;
            return true;
        }
        const Stopwatch stopwatch;
        cooked.path = source.path;
        cooked.guid = meta.guid;
        cooked.kind = source.kind;
        const bool done =
            source.kind == CookedKind::Scene ? cookScene(cooked, meta) : cookImage(cooked, meta);
        if (!done)
        {
            logError("{} is not cooked", source.path);
            return false;
        }
        ++m_cooked;
        u64 bytes = 0;
        for (const CookedFileEntry& file : cooked.files)
        {
            bytes += file.bytes;
        }
        logInfo("Cooked {} in {:.0f} ms: {} files, {:.1f} MiB", source.path, stopwatch.elapsedMilliseconds(),
                cooked.files.size(), static_cast<f64>(bytes) / (1024.0 * 1024.0));
        return true;
    }

    // The same for a level, after its models, which are among `sources`, those that are cooked. A level whose
    // models are not in the content folder is not a mistake: `cooked` stays as it was, without a path.
    [[nodiscard]] bool cookLevel(const Source& source, const LevelSource& read, const AssetMeta& meta,
                                 const CookedSource* previous, std::span<const CookedSource> sources,
                                 CookedSource& cooked)
    {
        const std::optional<scene::Level>& level = read.level;
        if (!level)
        {
            return false; // readLevels has logged why
        }
        std::vector<const CookedSource*> models;
        for (const scene::LevelModel& model : level->models)
        {
            if (!m_files.info(contentPath(model.path)))
            {
                logWarn("{} is left out: its model {} is not there", source.path, model.path);
                ++m_skipped;
                return true;
            }
            const auto found = std::ranges::find(sources, model.guid, &CookedSource::guid);
            if (found == sources.end() || found->kind != CookedKind::Scene)
            {
                logError("{} is not cooked: no scene that was cooked has the guid of its model {}",
                         source.path, model.path);
                return false;
            }
            models.push_back(&*found);
        }
        if (!hasItsMeshes(*level, models, source.path))
        {
            return false; // logged
        }
        const std::string lightmapPath = import::lightmapFilePath(source.path);
        const bool hasLightmaps = m_files.info(contentPath(lightmapPath)).has_value();
        const std::optional<std::vector<std::byte>> lightmaps =
            hasLightmaps ? m_files.readFile(contentPath(lightmapPath))
                         : std::optional(std::vector<std::byte>{});
        if (!lightmaps)
        {
            return false; // logged
        }
        const Hash128 key = levelKey(read.text, meta, models, *lightmaps);
        if (!m_force && previous != nullptr && previous->key == key && previous->guid == meta.guid &&
            hasItsFiles(*previous))
        {
            ++m_upToDate;
            cooked = *previous;
            return true;
        }
        cooked = {source.path, meta.guid, CookedKind::Level, key, {}, {}};
        if (hasLightmaps)
        {
            cooked.dependencies.push_back(lightmapPath);
            const std::optional<std::filesystem::path> path = m_files.nativePath(contentPath(lightmapPath));
            const std::optional<import::BakedLightmaps> baked =
                path ? import::readLightmapFile(*path) : std::nullopt;
            if (!baked || !cookLightmaps(*level, *baked, cooked) || !cookLightProbes(baked->probes, cooked) ||
                !cookReflections(baked->reflections, cooked))
            {
                return false; // logged
            }
        }
        const std::optional<CookedFileEntry> file =
            write(meta.guid, CookedKind::Level, import::writeCookedLevel(*level, key));
        if (!file)
        {
            return false; // logged
        }
        cooked.files.insert(cooked.files.begin(), *file);
        ++m_cooked;
        logInfo("Cooked {}: {} nodes, {:.1f} KiB", source.path, level->nodes.size(),
                static_cast<f64>(file->bytes) / 1024.0);
        return true;
    }

    // Adds what was done to `report`.
    void addTo(CookReport& report) const
    {
        report.cooked += m_cooked;
        report.upToDate += m_upToDate;
        report.skipped += m_skipped;
        report.filesWritten += m_filesWritten;
        report.filesReused += m_filesReused;
    }

private:
    // Whether the models have every mesh that the level places; logs the first that they do not have.
    [[nodiscard]] static bool hasItsMeshes(const scene::Level& level,
                                           std::span<const CookedSource* const> models, std::string_view path)
    {
        std::set<Guid> meshes;
        for (const CookedSource* const model : models)
        {
            for (const CookedFileEntry& file : model->files)
            {
                if (file.kind == CookedKind::Mesh)
                {
                    meshes.insert(file.guid);
                }
            }
        }
        for (const scene::LevelNode& node : level.nodes)
        {
            if (node.mesh.isValid() && !meshes.contains(node.mesh))
            {
                logError(
                    "{} is not cooked: the node {} ('{}') has a mesh that its models do not have: it was "
                    "renamed or removed there",
                    path, node.id, node.name);
                return false;
            }
        }
        return true;
    }

    // The hash of the layout that each mesh of `places` has now; nullopt, logged, when one cannot be read.
    [[nodiscard]] std::optional<std::map<Guid, Hash128>>
    layoutsOf(const scene::Level& level, std::span<const import::BakedPlace> places) const
    {
        std::map<Guid, Hash128> layouts;
        for (const import::BakedPlace& baked : places)
        {
            const std::optional<usize> node = scene::findNode(level, baked.place.node);
            if (!node || !level.nodes[*node].mesh.isValid())
            {
                continue;
            }
            const Guid& guid = level.nodes[*node].mesh;
            const auto [layout, isNew] = layouts.try_emplace(guid);
            if (!isNew)
            {
                continue;
            }
            const std::string path = cookedPath(guid, CookedKind::Mesh);
            const std::optional<std::vector<std::byte>> bytes = m_files.readFile(path);
            const std::optional<assets::SceneMesh> mesh =
                bytes ? assets::readCookedMesh(*bytes, path) : std::nullopt;
            if (!mesh)
            {
                return std::nullopt; // logged
            }
            layout->second = import::lightmapLayoutHash(*mesh);
        }
        return layouts;
    }

    // Adds to `cooked`, a level, its light probes, if there are any.
    [[nodiscard]] bool cookLightProbes(const assets::LightProbes& probes, CookedSource& cooked)
    {
        if (probes.isEmpty())
        {
            return true;
        }
        // The key of what is in it, and not that of the level: when this changes, they can be the same.
        Hasher hasher;
        hasher.add("light probes");
        hasher.addBytes(std::as_bytes(std::span(probes.grids)));
        hasher.addBytes(std::as_bytes(std::span(probes.probes)));
        const Hash128 key = hasher.finish();
        const Guid guid = assets::cookedLightProbesGuid(cooked.guid);
        std::optional<CookedFileEntry> file = reuse(guid, CookedKind::LightProbes, key);
        if (!file)
        {
            file = write(guid, CookedKind::LightProbes, import::writeCookedLightProbes(probes, key));
        }
        if (!file)
        {
            return false; // logged
        }
        cooked.files.push_back(*file);
        logInfo("{}: {} light probes, {:.1f} KiB", cooked.path, probes.probes.size(),
                static_cast<f64>(file->bytes) / 1024.0);
        return true;
    }

    // Adds to `cooked`, a level, its reflection probes, if there are any.
    [[nodiscard]] bool cookReflections(const std::vector<import::BakedReflection>& reflections,
                                       CookedSource& cooked)
    {
        if (reflections.empty())
        {
            return true;
        }
        assets::ReflectionProbes probes;
        std::vector<CookedFileEntry> images;
        for (usize i = 0; i < reflections.size(); ++i)
        {
            assets::ReflectionProbe& probe = probes.probes.emplace_back(reflections[i].probe);
            probe.image = derivedGuid(cooked.guid, "reflection", std::to_string(i));
            const std::optional<CookedFileEntry> image = writeImage(probe.image, reflections[i].image);
            if (!image)
            {
                return false; // logged
            }
            images.push_back(*image);
        }
        // As the light probes: the file stays as it is when a level changes and its probes do not.
        static_assert(std::has_unique_object_representations_v<Guid> &&
                      sizeof(assets::ReflectionProbe) == 16 * sizeof(f32) + sizeof(Guid));
        Hasher hasher;
        hasher.add("reflection probes");
        hasher.addBytes(std::as_bytes(std::span(probes.probes)));
        const Hash128 key = hasher.finish();
        const Guid guid = assets::cookedReflectionsGuid(cooked.guid);
        std::optional<CookedFileEntry> table = reuse(guid, CookedKind::Reflections, key);
        if (!table)
        {
            table = write(guid, CookedKind::Reflections, import::writeCookedReflections(probes, key));
        }
        if (!table)
        {
            return false; // logged
        }
        cooked.files.push_back(*table);
        cooked.files.insert(cooked.files.end(), images.begin(), images.end());
        logInfo("{}: {} reflection probes", cooked.path, probes.probes.size());
        return true;
    }

    // Adds to `cooked`, a level, the lightmaps that kay-bake has computed for it: of the objects that are
    // still there, with the same mesh. The others go without, until kay-bake runs again.
    [[nodiscard]] bool cookLightmaps(const scene::Level& level, const import::BakedLightmaps& baked,
                                     CookedSource& cooked)
    {
        KAY_PROFILE_ZONE("Cook lightmaps");
        const std::optional<std::map<Guid, Hash128>> layouts = layoutsOf(level, baked.places);
        if (!layouts)
        {
            return false; // logged
        }
        const std::vector<bool> lit = scene::lightmapNodes(level);
        assets::Lightmaps lightmaps;
        for (const import::BakedPlace& place : baked.places)
        {
            const std::optional<usize> node = scene::findNode(level, place.place.node);
            if (!node || !lit[*node])
            {
                continue;
            }
            if (layouts->at(level.nodes[*node].mesh) == place.layout)
            {
                lightmaps.places.push_back(place.place);
            }
        }
        const auto wanted = static_cast<usize>(std::ranges::count(lit, true));
        if (lightmaps.places.size() < wanted)
        {
            logWarn("{}: {} of its {} objects go without a lightmap: they are new, or their meshes have "
                    "changed, since kay-bake computed the others",
                    cooked.path, wanted - lightmaps.places.size(), wanted);
        }
        if (lightmaps.isEmpty())
        {
            return true;
        }
        std::vector<CookedFileEntry> images;
        for (usize i = 0; i < baked.pages.size(); ++i)
        {
            const import::BakedPage& page = baked.pages[i];
            const std::string number = std::to_string(i);
            assets::LightmapPage& record = lightmaps.pages.emplace_back();
            record = {page.width, page.height, derivedGuid(cooked.guid, "lightmap light", number),
                      derivedGuid(cooked.guid, "lightmap direction", number)};
            for (const auto& [guid, bytes] :
                 {std::pair(record.light, &page.light), std::pair(record.direction, &page.direction)})
            {
                const std::optional<CookedFileEntry> file = writeImage(guid, *bytes);
                if (!file)
                {
                    return false; // logged
                }
                images.push_back(*file);
            }
        }
        const std::optional<CookedFileEntry> table =
            write(assets::cookedLightmapsGuid(cooked.guid), CookedKind::Lightmaps,
                  import::writeCookedLightmaps(lightmaps, cooked.key));
        if (!table)
        {
            return false; // logged
        }
        cooked.files.push_back(*table);
        cooked.files.insert(cooked.files.end(), images.begin(), images.end());
        logInfo("{}: the lightmaps of {} objects, in {} pages", cooked.path, lightmaps.places.size(),
                lightmaps.pages.size());
        return true;
    }

    [[nodiscard]] bool isUpToDate(const Source& source, const AssetMeta& meta,
                                  const CookedSource& previous) const
    {
        if (previous.guid != meta.guid || previous.kind != source.kind)
        {
            return false;
        }
        return hasItsFiles(previous) &&
               sourceKey(m_files, {source.path, previous.dependencies}, meta, needsOf(meta)) == previous.key;
    }

    // What the levels ask of the meshes of a scene; nothing when no level has it.
    [[nodiscard]] const LightmapNeeds& needsOf(const AssetMeta& meta) const
    {
        static const LightmapNeeds kNone;
        const auto found = m_lightmaps.find(meta.guid);
        return found != m_lightmaps.end() ? found->second : kNone;
    }

    // Whether what was made of a source is still there.
    [[nodiscard]] bool hasItsFiles(const CookedSource& source) const
    {
        return std::ranges::all_of(source.files,
                                   [this](const CookedFileEntry& file)
                                   {
                                       const std::optional<io::FileInfo> info =
                                           m_files.info(cookedPath(file.guid, file.kind));
                                       return info && info->size == file.bytes;
                                   });
    }

    // The entry of a file that is already there with this key; nullopt when it has to be made.
    [[nodiscard]] std::optional<CookedFileEntry> reuse(const Guid& guid, CookedKind kind, const Hash128& key)
    {
        const std::string path = cookedPath(guid, kind);
        const std::optional<io::FileInfo> info = m_force ? std::nullopt : m_files.info(path);
        if (!info)
        {
            return std::nullopt;
        }
        const std::optional<std::vector<std::byte>> start =
            m_files.readRange(path, 0, std::min<u64>(info->size, assets::kCookedKeyBytes));
        if (!start || assets::cookedKey(*start, kind) != key)
        {
            return std::nullopt;
        }
        ++m_filesReused;
        return CookedFileEntry{guid, kind, info->size};
    }

    [[nodiscard]] std::optional<CookedFileEntry> write(const Guid& guid, CookedKind kind,
                                                       std::span<const std::byte> bytes)
    {
        if (!m_files.writeFileAtomic(cookedPath(guid, kind), bytes))
        {
            return std::nullopt; // logged
        }
        ++m_filesWritten;
        return CookedFileEntry{guid, kind, bytes.size()};
    }

    // Writes an image that is a KTX2 file already, unless it is there.
    [[nodiscard]] std::optional<CookedFileEntry> writeImage(const Guid& guid,
                                                            std::span<const std::byte> bytes)
    {
        const std::optional<Hash128> key = assets::cookedKey(
            bytes.first(std::min(bytes.size(), assets::kCookedKeyBytes)), CookedKind::Image);
        std::optional<CookedFileEntry> file = key ? reuse(guid, CookedKind::Image, *key) : std::nullopt;
        return file ? file : write(guid, CookedKind::Image, bytes);
    }

    // `lightmap` is what the levels ask of its layout; nullptr when none lights it with a lightmap.
    [[nodiscard]] std::optional<CookedFileEntry> cookMesh(const Guid& guid, assets::SceneMesh& mesh,
                                                          const import::MeshOptimizerOptions& options,
                                                          const scene::LightmapNeed* lightmap)
    {
        const Hash128 key = meshKey(mesh, options, lightmap);
        if (std::optional<CookedFileEntry> file = reuse(guid, CookedKind::Mesh, key))
        {
            return file;
        }
        if (lightmap != nullptr &&
            import::unwrapLightmap(mesh, {lightmap->texelsPerUnit, lightmap->maxSide}) !=
                import::LightmapLayoutSource::None)
        {
            ++m_layouts;
            m_layoutTexels += u64{mesh.lightmap.width} * mesh.lightmap.height;
        }
        import::optimizeMesh(mesh, options);
        return write(guid, CookedKind::Mesh, import::writeCookedMesh(mesh, key));
    }

    // Before cookMesh, which adds the levels of detail to the mesh.
    [[nodiscard]] std::optional<CookedFileEntry> cookCollision(const Guid& meshGuid,
                                                               const assets::SceneMesh& mesh, f32 scale,
                                                               std::span<const assets::Material> materials)
    {
        const Guid guid = assets::cookedCollisionGuid(meshGuid);
        const std::vector<physics::SurfaceId> surfaces = import::partSurfaces(mesh, materials);
        const Hash128 key = collisionKey(mesh, scale, surfaces);
        if (std::optional<CookedFileEntry> file = reuse(guid, CookedKind::Collision, key))
        {
            return file;
        }
        return write(guid, CookedKind::Collision,
                     import::writeCookedCollision(
                         import::saveCollision(import::buildCollision(mesh, scale, surfaces)), key));
    }

    [[nodiscard]] std::optional<CookedFileEntry> cookPixels(const Guid& guid,
                                                            std::span<const std::byte> encoded,
                                                            const import::TextureOptions& options,
                                                            std::string_view name)
    {
        const Hash128 key = imageKey(encoded, options);
        if (std::optional<CookedFileEntry> file = reuse(guid, CookedKind::Image, key))
        {
            return file;
        }
        // As the file has it: buildTexture makes the levels.
        assets::ImageLoadOptions asItIs;
        asItIs.colorSpace = import::colorSpaceOf(options.use);
        asItIs.generateMips = false;
        asItIs.maxSize = assets::kAnyImageSize;
        std::optional<assets::Image> image = import::decodeImage(encoded, name, asItIs);
        if (image)
        {
            image = import::buildTexture(std::move(*image), options, name, &m_jobs);
        }
        const std::optional<std::vector<std::byte>> file =
            image ? import::writeKtx2(*image, key) : std::nullopt;
        if (!file)
        {
            return std::nullopt; // logged
        }
        return write(guid, CookedKind::Image, *file);
    }

    // Reads the .gltf or .glb of `cooked`, and fills its dependencies.
    [[nodiscard]] std::optional<import::GltfFile> readScene(CookedSource& cooked) const
    {
        const std::optional<std::filesystem::path> path = m_files.nativePath(contentPath(cooked.path));
        std::optional<import::GltfFile> gltf = path ? import::readGltf(*path) : std::nullopt;
        if (!gltf)
        {
            return std::nullopt; // readGltf has logged why
        }
        const std::filesystem::path folder =
            std::filesystem::path(std::u8string(cooked.path.begin(), cooked.path.end())).parent_path();
        for (const std::filesystem::path& dependency : gltf->dependencies)
        {
            const std::u8string inside = (folder / dependency).lexically_normal().generic_u8string();
            cooked.dependencies.emplace_back(inside.begin(), inside.end());
            if (cooked.dependencies.back().starts_with(".."))
            {
                logError("{} uses {}, which is outside the content folder", cooked.path,
                         toUtf8String(dependency));
                return std::nullopt;
            }
        }
        std::ranges::sort(cooked.dependencies);
        if (!gltf->complete)
        {
            return std::nullopt; // logged too
        }
        return gltf;
    }

    [[nodiscard]] bool cookScene(CookedSource& cooked, const AssetMeta& meta)
    {
        std::optional<import::GltfFile> gltf = readScene(cooked);
        if (!gltf)
        {
            return false;
        }
        const std::optional<Hash128> key =
            sourceKey(m_files, {cooked.path, cooked.dependencies}, meta, needsOf(meta));
        if (!key)
        {
            return false;
        }
        cooked.key = *key;
        if (!applySettings(gltf->asset, meta, cooked.path))
        {
            return false; // logged
        }

        std::vector<assets::SceneMesh>& meshes = gltf->asset.meshes;
        const std::vector<import::EncodedImage>& images = gltf->images;
        std::vector<Guid> guids = assets::cookedMeshGuids(meta.guid, meshes);
        std::array<UniqueNames, 2> imageNames; // an image can be there twice, once for each color space
        for (const import::EncodedImage& image : images)
        {
            const bool srgb = import::colorSpaceOf(image.use) == assets::ColorSpace::Srgb;
            guids.push_back(derivedGuid(meta.guid, srgb ? "image, srgb" : "image, linear",
                                        imageNames[srgb ? 0 : 1].next(image.name)));
        }

        std::vector<std::optional<CookedFileEntry>> files(guids.size());
        const usize meshCount = meshes.size();
        std::vector<std::optional<CookedFileEntry>> collisions(meshCount);
        const std::vector<f32> scales = import::largestScales(gltf->asset);
        const LightmapNeeds& needs = needsOf(meta);
        m_layouts = 0;
        m_layoutTexels = 0;
        m_jobs.parallelFor(static_cast<u32>(guids.size()), 1,
                           [&](u32 begin, u32 end, u32)
                           {
                               for (usize i = begin; i < end; ++i)
                               {
                                   if (i < meshCount)
                                   {
                                       collisions[i] = cookCollision(guids[i], meshes[i], scales[i],
                                                                     gltf->asset.materials);
                                       const auto need = needs.find(guids[i]);
                                       files[i] = cookMesh(guids[i], meshes[i], meta.meshes,
                                                           need != needs.end() ? &need->second : nullptr);
                                   }
                                   else
                                   {
                                       const import::EncodedImage& image = images[i - meshCount];
                                       import::TextureOptions options = meta.textures;
                                       options.use = image.use;
                                       options.alphaCutoff = image.alphaCutoff;
                                       files[i] = cookPixels(guids[i], image.bytes, options, image.name);
                                   }
                               }
                           });
        if (m_layouts > 0)
        {
            logInfo("{}: {} meshes laid flat for the lightmaps, {:.2f} million texels", cooked.path,
                    m_layouts.load(), static_cast<f64>(m_layoutTexels.load()) / 1e6);
        }
        // In the order in which a scene loads them: the meshes, their shapes, the images.
        files.insert(files.begin() + static_cast<std::ptrdiff_t>(meshCount), collisions.begin(),
                     collisions.end());
        if (!std::ranges::all_of(files, [](const auto& file) { return file.has_value(); }))
        {
            return false;
        }
        const std::span<const Guid> all(guids);
        const std::optional<CookedFileEntry> scene =
            write(meta.guid, CookedKind::Scene,
                  import::writeCookedScene(gltf->asset, all.first(meshCount), all.subspan(meshCount), *key));
        if (!scene)
        {
            return false;
        }
        cooked.files.push_back(*scene);
        for (const std::optional<CookedFileEntry>& file : files)
        {
            cooked.files.push_back(*file);
        }
        return true;
    }

    [[nodiscard]] bool cookImage(CookedSource& cooked, const AssetMeta& meta)
    {
        const std::optional<Hash128> key = sourceKey(m_files, {cooked.path, {}}, meta, needsOf(meta));
        const std::optional<std::vector<std::byte>> encoded = m_files.readFile(contentPath(cooked.path));
        if (!key || !encoded)
        {
            return false;
        }
        cooked.key = *key;
        const std::optional<CookedFileEntry> file =
            cookPixels(meta.guid, *encoded, meta.textures, cooked.path);
        if (!file)
        {
            return false;
        }
        cooked.files.push_back(*file);
        return true;
    }

    const io::FileSystem& m_files;
    JobSystem& m_jobs;
    bool m_force = false;
    const std::map<Guid, LightmapNeeds>& m_lightmaps; // by the Guid of the scene
    // Of the scene that is being cooked: the meshes that now have a layout.
    std::atomic<u32> m_layouts = 0;
    std::atomic<u64> m_layoutTexels = 0;
    std::atomic<u32> m_cooked = 0;
    std::atomic<u32> m_upToDate = 0;
    std::atomic<u32> m_skipped = 0;
    std::atomic<u32> m_filesWritten = 0;
    std::atomic<u32> m_filesReused = 0;
};

// Removes the cooked files that `index` does not list, and only them: a Guid and ".k" with something after
// it, which are the names of assets::cookedFileName, in this version of the cooker and in those before.
[[nodiscard]] u32 removeUnused(const io::FileSystem& files, const CookedIndex& index)
{
    std::set<std::string> used;
    for (const CookedSource& source : index.sources())
    {
        for (const CookedFileEntry& file : source.files)
        {
            used.insert(assets::cookedFileName(file.guid, file.kind));
        }
    }
    u32 removed = 0;
    for (const io::DirectoryEntry& entry :
         files.listDirectory(kCooked).value_or(std::vector<io::DirectoryEntry>{}))
    {
        const std::string_view name = entry.name;
        const usize dot = name.find('.');
        if (entry.isDirectory || dot == std::string_view::npos || !name.substr(dot).starts_with(".k") ||
            !guidFromText(name.substr(0, dot)) || used.contains(entry.name))
        {
            continue;
        }
        const std::optional<std::filesystem::path> path =
            files.nativePath(std::format("{}{}", kCooked, entry.name));
        std::error_code error;
        if (path && std::filesystem::remove(*path, error))
        {
            ++removed;
        }
    }
    return removed;
}

// Writes the index, unless it is already like this: a build looks at the time of the file.
[[nodiscard]] bool writeIndex(const io::FileSystem& files, const CookedIndex& index)
{
    const std::string path = std::format("{}{}", kCooked, assets::kCookedIndexName);
    const std::optional<std::string> text = index.toJson().toText();
    if (!text)
    {
        return false;
    }
    if (files.info(path) && files.readText(path) == text)
    {
        return true;
    }
    return files.writeTextAtomic(path, *text);
}

[[nodiscard]] bool holds(const io::Package& package, std::string_view path, std::span<const std::byte> bytes)
{
    const io::Package::File* const file = package.find(path);
    if (file == nullptr || file->size != bytes.size())
    {
        return false;
    }
    const std::optional<std::vector<std::byte>> held = package.read(*file, 0, static_cast<usize>(file->size));
    return held && std::ranges::equal(*held, bytes);
}

// Whether the package in `path` holds what `indexText`, the text of the index, lists, the files of `data` and
// no other data file.
[[nodiscard]] bool isPackageUpToDate(const std::filesystem::path& path, std::string_view indexText,
                                     std::span<const DataFile> data)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        return false;
    }
    const std::optional<io::Package> package = io::Package::open(path);
    // The keys in the index stand for the bytes of the cooked files too.
    return package &&
           holds(*package, std::format("{}/{}", assets::kCookedFolder, assets::kCookedIndexName),
                 std::as_bytes(std::span(indexText))) &&
           package->files().size() == package->filesIn(assets::kCookedFolder).size() + data.size() &&
           std::ranges::all_of(data,
                               [&](const DataFile& file) { return holds(*package, file.path, file.bytes); });
}

// Puts in the package `path` the files of `data`, which a program reads first, then the index and the files
// that it lists, in the order in which a scene loads them: the scene, its meshes, their shapes, its images.
[[nodiscard]] bool writePackage(const io::FileSystem& files, const CookedIndex& index,
                                std::span<const DataFile> data, const std::filesystem::path& path,
                                JobSystem& jobs)
{
    KAY_PROFILE_ZONE("Write package");
    const Stopwatch stopwatch;
    std::vector<std::string> names{std::string(assets::kCookedIndexName)};
    for (const CookedSource& source : index.sources())
    {
        for (const CookedFileEntry& file : source.files)
        {
            names.push_back(assets::cookedFileName(file.guid, file.kind));
        }
    }
    std::optional<io::PackageWriter> package = io::PackageWriter::create(path, jobs);
    if (!package)
    {
        return false; // create has logged why
    }
    for (const DataFile& file : data)
    {
        if (!package->add(file.path, file.bytes))
        {
            return false; // logged
        }
    }
    for (const std::string& name : names)
    {
        const std::optional<std::vector<std::byte>> bytes =
            files.readFile(std::format("{}{}", kCooked, name));
        if (!bytes || !package->add(std::format("{}/{}", assets::kCookedFolder, name), *bytes))
        {
            return false; // logged
        }
    }
    if (!package->finish())
    {
        return false; // logged
    }
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    logInfo("Package {}: {} files, {:.1f} MiB, in {:.0f} ms", toUtf8String(path.filename()),
            names.size() + data.size(), error ? 0.0 : static_cast<f64>(size) / (1024.0 * 1024.0),
            stopwatch.elapsedMilliseconds());
    return true;
}

} // namespace

std::optional<CookReport> cookContent(const CookOptions& options, JobSystem& jobs)
{
    KAY_PROFILE_ZONE("Cook content");
    std::error_code error;
    std::filesystem::create_directories(options.cookedFolder, error);
    if (error)
    {
        logError("Cannot create the folder '{}': {}", toUtf8String(options.cookedFolder), error.message());
        return std::nullopt;
    }
    io::FileSystem files;
    if (!files.mount("content", options.contentFolder, io::MountAccess::ReadWrite) ||
        !files.mount("cooked", options.cookedFolder, io::MountAccess::ReadWrite))
    {
        return std::nullopt; // mount has logged why
    }
    const std::optional<FolderLock> lock = FolderLock::acquire(options.cookedFolder);
    std::vector<Source> found;
    std::vector<std::string> dataPaths;
    if (!lock || !findSources(files, "", found, dataPaths))
    {
        return std::nullopt;
    }
    const CookedIndex previous = CookedIndex::load(files, "cooked:").value_or(CookedIndex{});

    CookReport report;
    const std::vector<DataFile> data = readData(files, dataPaths, report.failed);
    const std::map<std::string, LevelSource> levels = readLevels(files, found);
    const std::map<Guid, LightmapNeeds> lightmaps = lightmapNeeds(levels);
    Cooker cooker(files, jobs, options.force, lightmaps);
    std::vector<CookedSource> cooked;
    std::set<std::string> partsOfScenes;
    std::map<Guid, std::string> owners;
    const auto cookAll = [&](CookedKind kind)
    {
        std::vector<Source> sources;
        std::ranges::copy_if(found, std::back_inserter(sources), [&](const Source& source)
                             { return source.kind == kind && !partsOfScenes.contains(source.path); });
        // One after the other: each splits its own work, and only one at a time has its files in memory.
        for (const Source& source : sources)
        {
            const CookedSource* const before = previous.find(source.path);
            const std::optional<AssetMeta> meta = loadOrCreateMeta(files, contentPath(source.path), kind);
            CookedSource result;
            bool done = false;
            if (meta)
            {
                const auto [owner, isNew] = owners.try_emplace(meta->guid, source.path);
                if (isNew)
                {
                    done = kind == CookedKind::Level ? cooker.cookLevel(source, levels.at(source.path), *meta,
                                                                        before, cooked, result)
                                                     : cooker.cook(source, *meta, before, result);
                }
                else
                {
                    logError(
                        "{} and {} have the same guid: one was copied with its .meta file. Delete the .meta "
                        "of the copy, and kay-cook gives it another",
                        owner->second, source.path);
                }
            }
            partsOfScenes.insert(result.dependencies.begin(), result.dependencies.end());
            if (done)
            {
                if (!result.path.empty()) // a level that was left out has none
                {
                    cooked.push_back(std::move(result));
                }
                continue;
            }
            ++report.failed;
            if (before != nullptr)
            {
                // The engine goes on with what there was, and the next cook tries again.
                partsOfScenes.insert(before->dependencies.begin(), before->dependencies.end());
                cooked.push_back(*before);
            }
        }
    };
    cookAll(CookedKind::Scene); // first: they say which images are theirs
    cookAll(CookedKind::Image);
    cookAll(CookedKind::Level); // after the scenes, which have their meshes

    CookedIndex index;
    index.setSources(std::move(cooked));
    if (!writeIndex(files, index))
    {
        return std::nullopt; // logged
    }
    report.filesRemoved = removeUnused(files, index);
    for (const CookedSource& source : index.sources())
    {
        for (const CookedFileEntry& file : source.files)
        {
            report.totalBytes += file.bytes;
        }
    }
    cooker.addTo(report);
    if (!options.package.empty())
    {
        const std::string indexText =
            files.readText(std::format("{}{}", kCooked, assets::kCookedIndexName)).value_or("");
        if (options.force || !isPackageUpToDate(options.package, indexText, data))
        {
            if (!writePackage(files, index, data, options.package, jobs))
            {
                return std::nullopt; // logged
            }
            report.packageWritten = true;
        }
    }
    return report;
}

} // namespace kay::cook
