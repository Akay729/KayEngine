// SPDX-License-Identifier: MIT
#include "SceneSetup.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "PhysicsScene.h"
#include "SceneLights.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SphereGrid.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/import/Gltf.h"
#include "kay/import/ImageFile.h"
#include "kay/io/FileSystem.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Level.h"

namespace kay::sandbox
{
namespace
{

// The field of view the sphere grid is seen with.
constexpr f32 kSphereGridFov = math::radians(20.0f);

// The cube (assets::makeCube) as a scene asset, as if it came from a glTF file: one mesh with one part, a
// material with `checker` as its base color, and a node at the origin. It goes to the GPU and into the scene
// the way a room does.
[[nodiscard]] assets::SceneAsset makeCubeAsset(assets::Image checker)
{
    const assets::Mesh cube = assets::makeCube(1.0f);
    assets::SceneAsset asset;
    assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "Cube";
    mesh.vertices = cube.vertices;
    mesh.indices.assign(cube.indices.begin(), cube.indices.end());
    assets::MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size());
    part.material = 0;
    part.bounds = cube.bounds;
    mesh.parts.push_back(part);
    mesh.bounds = cube.bounds;

    assets::Material& material = asset.materials.emplace_back();
    material.name = "Checker";
    material.baseColorTexture = 0;
    material.metallicFactor = 0.0f; // glTF's default is 1: a metal
    material.roughnessFactor = 0.8f;
    asset.images.push_back(assets::SceneImage{"checker.png", std::move(checker)});

    assets::Node& node = asset.nodes.emplace_back();
    node.name = "Cube";
    constexpr std::array<f32, 16> kIdentity = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                               0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    node.localTransform = kIdentity;
    node.worldTransform = kIdentity;
    node.mesh = 0;
    return asset;
}

// Moves the lights of `asset` out of it.
[[nodiscard]] std::vector<import::PlacedLight> takeLights(assets::SceneAsset& asset)
{
    std::vector<import::PlacedLight> lights = placedLights(asset);
    for (assets::Node& node : asset.nodes)
    {
        node.light = assets::kNoIndex;
    }
    asset.lights.clear();
    return lights;
}

// Adds `copies` - 1 copies of the nodes with a mesh of `asset`, which have no parent, and moves them all into
// rows and columns on the XY plane, around the origin.
void placeCopies(assets::SceneAsset& asset, u32 copies)
{
    const math::Vec3 size = sceneBounds(asset).size();
    constexpr f32 kDistance = 1.25f; // between the centers, in sizes of a copy
    u32 columns = 1;
    while (columns * columns < copies)
    {
        ++columns;
    }
    const u32 rows = (copies + columns - 1) / columns;
    const std::vector<assets::Node> originals = asset.nodes;
    asset.nodes.clear();
    asset.nodes.reserve(originals.size() * copies);
    for (u32 copy = 0; copy < copies; ++copy)
    {
        const f32 x = (static_cast<f32>(copy % columns) - 0.5f * static_cast<f32>(columns - 1)) * size.x;
        const f32 y = (static_cast<f32>(copy / columns) - 0.5f * static_cast<f32>(rows - 1)) * size.y;
        for (const assets::Node& original : originals)
        {
            if (original.mesh == assets::kNoIndex)
            {
                if (copy == 0)
                {
                    asset.nodes.push_back(original);
                }
                continue;
            }
            assets::Node& node = asset.nodes.emplace_back(original);
            for (std::array<f32, 16>* transform : {&node.localTransform, &node.worldTransform})
            {
                (*transform)[12] += kDistance * x;
                (*transform)[13] += kDistance * y;
            }
        }
    }
}

// The Guid of what kay-cook made of `source`, a path inside the content folder such as "scenes/room.glb";
// nullopt when the sources are to be read, or it has not been cooked.
[[nodiscard]] std::optional<Guid> findCooked(const SceneFolders& folders, const std::string& source,
                                             assets::CookedKind kind)
{
    if (folders.cooked == nullptr)
    {
        return std::nullopt;
    }
    const std::optional<assets::CookedIndex> index = assets::CookedIndex::load(*folders.cooked, kCookedPath);
    const assets::CookedSource* const cooked = index ? index->find(source) : nullptr;
    if (cooked == nullptr || cooked->kind != kind)
    {
        logWarn("{} has not been cooked: its source is read, which takes longer", source);
        return std::nullopt;
    }
    return cooked->guid;
}

// The camera where the level says that who plays starts; otherwise in the first cell, or as the size of the
// scene asks.
void chooseStart(SceneSetup& setup)
{
    const math::Aabb bounds = sceneBounds(setup.asset);
    const f32 verticalFov = scene::Camera{}.verticalFov;
    setup.start =
        setup.asset.cells.empty() ? startingView(bounds, verticalFov) : levelView(setup.asset, verticalFov);
    if (setup.level)
    {
        const std::vector<scene::LevelNode>& nodes = setup.level->nodes;
        if (const auto node = std::ranges::find(nodes, true, &scene::LevelNode::start); node != nodes.end())
        {
            const math::Mat4 place = math::matrixFromColumns(
                setup.asset.nodes[static_cast<usize>(node - nodes.begin())].worldTransform);
            setup.start.position = math::Vec3(place[3]) + math::Vec3(0.0f, kEyeHeight, 0.0f);
            setup.start.target = setup.start.position - math::Vec3(place[2]);
        }
    }
    if (!setup.asset.cells.empty())
    {
        logInfo("A level of {} cells and {} portals", setup.asset.cells.size(), setup.asset.portals.size());
    }
    logInfo("Scene bounds from ({:.2f}, {:.2f}, {:.2f}) to ({:.2f}, {:.2f}, {:.2f}) m; the camera starts at "
            "({:.2f}, {:.2f}, {:.2f})",
            bounds.min.x, bounds.min.y, bounds.min.z, bounds.max.x, bounds.max.y, bounds.max.z,
            setup.start.position.x, setup.start.position.y, setup.start.position.z);
}

// setUpScene for the glTF file in `path`; `inContent` when it is the one of the content folder.
[[nodiscard]] std::optional<SceneSetup> setUpSceneFile(const std::filesystem::path& path, bool inContent,
                                                       const SceneFolders& folders, JobSystem* jobs,
                                                       u32 maxImageSize)
{
    const Stopwatch stopwatch;
    const std::optional<Guid> cooked =
        inContent ? findCooked(folders, toUtf8String(path.lexically_relative(folders.content)),
                               assets::CookedKind::Scene)
                  : std::nullopt;
    SceneSetup setup;
    if (cooked)
    {
        std::optional<assets::CookedScene> parts =
            assets::openCookedScene(*folders.cooked, kCookedPath, *cooked);
        if (!parts)
        {
            return std::nullopt; // logged
        }
        setup.cooked = CookedContent{*cooked, std::nullopt, std::nullopt, std::move(*parts)};
    }
    if (cooked && folders.stream)
    {
        setup.asset = setup.cooked->parts.asset;
        setup.toLoad = true;
        logInfo("Scene {}, cooked: {} meshes and {} images to load while it is drawn",
                toUtf8String(path.filename()), setup.asset.meshes.size(), setup.asset.images.size());
    }
    else
    {
        std::optional<assets::SceneAsset> asset =
            cooked ? assets::loadCookedScene(*folders.cooked, kCookedPath, *cooked, jobs, maxImageSize)
                   : import::loadGltf(path, jobs);
        if (!asset)
        {
            return std::nullopt; // logged
        }
        for (assets::SceneImage& image : asset->images)
        {
            assets::limitSize(image.image, maxImageSize); // those of a source: the cooked ones already are
        }
        setup.asset = std::move(*asset);
        logInfo("Scene {}, {}: read in {:.0f} ms", toUtf8String(path.filename()),
                cooked ? "cooked" : "from its source", stopwatch.elapsedMilliseconds());
    }
    setup.lights = takeLights(setup.asset);
    setup.name = toUtf8String(path.filename());
    setup.fromFile = true;

    const std::filesystem::path lightsFile = lightsPath(path);
    std::error_code error;
    if (std::filesystem::exists(lightsFile, error))
    {
        std::optional<assets::SceneAsset> lights = import::loadGltf(lightsFile, jobs);
        if (!lights)
        {
            return std::nullopt; // loadGltf has logged why
        }
        setup.lights = takeLights(*lights);
        logInfo("Scene lights: the {} of {}", setup.lights.size(), toUtf8String(lightsFile));
    }

    chooseStart(setup);
    return setup;
}

// The level in `path`; `inContent` when it is the one of the content folder.
[[nodiscard]] std::optional<scene::Level>
readLevel(const std::filesystem::path& path, const std::optional<Guid>& cooked, const SceneFolders& folders)
{
    if (cooked)
    {
        return scene::openCookedLevel(*folders.cooked, kCookedPath, *cooked);
    }
    const std::optional<std::string> text = readTextFile(path);
    return text ? scene::levelFromText(*text, toUtf8String(path.filename())) : std::nullopt;
}

// The level with its models, read from their sources.
[[nodiscard]] std::optional<assets::SceneAsset> loadFromSources(const scene::Level& level,
                                                                std::string_view name,
                                                                const SceneFolders& folders, JobSystem* jobs)
{
    std::vector<assets::CookedScene> models;
    for (const scene::LevelModel& model : level.models)
    {
        std::optional<assets::SceneAsset> asset =
            import::loadGltf(folders.content / std::filesystem::path(model.path), jobs);
        if (!asset)
        {
            return std::nullopt; // logged
        }
        assets::CookedScene& scene = models.emplace_back();
        scene.meshes = assets::cookedMeshGuids(model.guid, asset->meshes);
        scene.images.resize(asset->images.size()); // nobody reads them by name
        scene.asset = std::move(*asset);
    }
    std::optional<assets::CookedScene> whole = scene::buildLevel(level, std::move(models), name);
    return whole ? std::optional(std::move(whole->asset)) : std::nullopt;
}

} // namespace

std::vector<Guid> cookedScenes(const CookedContent& content)
{
    std::vector<Guid> scenes;
    if (content.scene)
    {
        scenes.push_back(*content.scene);
    }
    else if (content.level)
    {
        for (const scene::LevelModel& model : content.level->models)
        {
            scenes.push_back(model.guid);
        }
    }
    return scenes;
}

std::optional<assets::CookedScene> openCookedParts(const io::FileSystem& files, std::string_view folder,
                                                   const CookedContent& content)
{
    KAY_ASSERT(content.scene || content.level);
    return content.scene ? assets::openCookedScene(files, folder, *content.scene)
                         : scene::openLevelParts(files, folder, *content.level, "The level");
}

std::filesystem::path resolveScenePath(std::string_view argument, const std::filesystem::path& scenesFolder)
{
    const std::filesystem::path given(argument);
    std::error_code error;
    if (std::filesystem::is_regular_file(given, error))
    {
        return given;
    }
    return scenesFolder / given;
}

math::Aabb sceneBounds(const assets::SceneAsset& asset)
{
    math::Aabb bounds;
    for (const assets::Node& node : asset.nodes)
    {
        if (node.mesh < asset.meshes.size())
        {
            bounds.merge(math::transform(math::matrixFromColumns(node.worldTransform),
                                         asset.meshes[node.mesh].bounds));
        }
    }
    return bounds;
}

bool givesLuminances(const assets::SceneAsset& asset)
{
    return std::ranges::any_of(asset.materials, [](const assets::Material& material)
                               { return material.emissiveStrength != 1.0f; });
}

StartingView startingView(const math::Aabb& bounds, f32 verticalFov)
{
    StartingView view;
    view.verticalFov = verticalFov;
    if (bounds.isEmpty())
    {
        return view;
    }
    const math::Vec3 center = bounds.center();
    const math::Vec3 size = bounds.size();
    if (size.x >= kMinWalkableSize && size.y >= kMinWalkableSize && size.z >= kMinWalkableSize)
    {
        const math::Vec3 along =
            size.z >= size.x ? math::Vec3(0.0f, 0.0f, -1.0f) : math::Vec3(-1.0f, 0.0f, 0.0f);
        view.position = center;
        view.target = center + along;
        return view;
    }
    // The sphere around the box fits the vertical field of view; the horizontal one is wider on a screen
    // in landscape.
    const f32 radius = std::max(glm::length(size) * 0.5f, 0.01f);
    const f32 distance = radius / std::sin(verticalFov * 0.5f);
    const math::Vec3 direction = glm::normalize(math::Vec3(1.0f, 0.8f, 1.5f));
    view.position = center + direction * distance;
    view.target = center;
    return view;
}

StartingView levelView(const assets::SceneAsset& asset, f32 verticalFov)
{
    StartingView view;
    view.verticalFov = verticalFov;
    if (asset.cells.empty())
    {
        return view;
    }
    const math::Aabb& bounds = asset.cells.front().bounds;
    view.position = bounds.center();
    view.position.y = std::min(bounds.min.y + kEyeHeight, view.position.y);
    view.target = view.position + math::Vec3(0.0f, 0.0f, -1.0f);
    const auto portal = std::ranges::find_if(asset.portals, [](const assets::Portal& candidate)
                                             { return candidate.cells[0] == 0 || candidate.cells[1] == 0; });
    if (portal != asset.portals.end())
    {
        view.target = math::Vec3(0.0f);
        for (const math::Vec3& corner : portal->corners)
        {
            view.target += corner / static_cast<f32>(portal->corners.size());
        }
        view.target.y = view.position.y;
    }
    return view;
}

StartingView frontView(const math::Aabb& bounds, f32 verticalFov)
{
    StartingView view;
    view.verticalFov = verticalFov;
    if (bounds.isEmpty())
    {
        return view;
    }
    constexpr f32 kMargin = 1.1f;
    const math::Vec3 size = bounds.size();
    const f32 toFrontFace = kMargin * size.y * 0.5f / std::tan(verticalFov * 0.5f);
    view.target = bounds.center();
    view.position = view.target + math::Vec3(0.0f, 0.0f, size.z * 0.5f + toFrontFace);
    return view;
}

bool namesSceneFile(std::string_view argument)
{
    return !argument.empty() && argument != kSphereGridName && argument != kPhysicsSceneName;
}

std::optional<SceneSetup> setUpScene(std::string_view argument, const SceneFolders& folders, JobSystem* jobs,
                                     u32 copies, u32 maxImageSize)
{
    KAY_PROFILE_ZONE("Set up scene");
    if (copies > 1 && (namesSceneFile(argument) || argument == kPhysicsSceneName))
    {
        logError("Only the cube and the spheres can be there in many copies, not {}", argument);
        return std::nullopt;
    }
    const auto tooMany = [copies](const assets::SceneAsset& asset)
    {
        const auto objects = static_cast<u64>(std::count_if(asset.nodes.begin(), asset.nodes.end(),
                                                            [](const assets::Node& node)
                                                            { return node.mesh != assets::kNoIndex; }));
        if (copies * objects <= kMaxCopiedNodes)
        {
            return false;
        }
        logError("{} copies of {} objects are too many: at most {} objects", copies, objects,
                 kMaxCopiedNodes);
        return true;
    };
    if (argument.empty())
    {
        const std::optional<Guid> cooked =
            findCooked(folders, "textures/checker.png", assets::CookedKind::Image);
        std::optional<assets::Image> checker =
            cooked ? assets::loadCookedImage(*folders.cooked, kCookedPath, *cooked, maxImageSize)
                   : import::loadImage(folders.content / "textures" / "checker.png");
        if (!checker)
        {
            return std::nullopt; // logged
        }
        assets::limitSize(*checker, maxImageSize);
        SceneSetup setup;
        setup.asset = makeCubeAsset(std::move(*checker));
        if (cooked)
        {
            CookedContent& content = setup.cooked.emplace();
            content.parts.asset.materials = setup.asset.materials;
            content.parts.asset.images.emplace_back().name = setup.asset.images[0].name;
            content.parts.images = {*cooked};
        }
        setup.name = "cube";
        // From here it shows its front, right and top faces.
        setup.start.position = math::Vec3(1.6f, 1.3f, 2.4f);
        setup.start.target = math::Vec3(0.0f);
        if (copies > 1)
        {
            if (tooMany(setup.asset))
            {
                return std::nullopt;
            }
            placeCopies(setup.asset, copies);
            setup.start = frontView(sceneBounds(setup.asset), kSphereGridFov);
        }
        return setup;
    }
    if (argument == kSphereGridName)
    {
        SceneSetup setup;
        setup.asset = assets::makeSphereGrid();
        setup.lights = takeLights(setup.asset);
        setup.name = kSphereGridName;
        if (copies > 1)
        {
            if (tooMany(setup.asset))
            {
                return std::nullopt;
            }
            placeCopies(setup.asset, copies);
        }
        setup.start = frontView(sceneBounds(setup.asset), kSphereGridFov);
        return setup;
    }
    if (argument == kPhysicsSceneName)
    {
        return makePhysicsScene();
    }
    const std::filesystem::path scenesFolder = folders.content / "scenes";
    const std::filesystem::path path = resolveScenePath(argument, scenesFolder);
    std::optional<SceneSetup> setup = setUpSceneFile(
        path, path == scenesFolder / std::filesystem::path(argument), folders, jobs, maxImageSize);
    if (setup)
    {
        setup->lightsSavePaths = lightsSavePaths(path, scenesFolder, folders.source / "scenes");
    }
    return setup;
}

std::filesystem::path resolveLevelPath(std::string_view argument, const std::filesystem::path& levelsFolder)
{
    const std::filesystem::path given(argument);
    std::error_code error;
    if (std::filesystem::is_regular_file(given, error))
    {
        return given;
    }
    std::string name(argument);
    if (!name.ends_with(scene::kLevelFileSuffix))
    {
        name += scene::kLevelFileSuffix;
    }
    return levelsFolder / std::filesystem::path(name);
}

std::optional<SceneSetup> setUpLevel(std::string_view argument, const SceneFolders& folders, JobSystem* jobs,
                                     u32 maxImageSize)
{
    KAY_PROFILE_ZONE("Set up level");
    const Stopwatch stopwatch;
    const std::filesystem::path levelsFolder = folders.content / "levels";
    const std::filesystem::path path = resolveLevelPath(argument, levelsFolder);
    const bool inContent = path.parent_path() == levelsFolder;
    SceneSetup setup;
    setup.name = toUtf8String(path.filename());
    setup.fromFile = true;
    const std::optional<Guid> guid =
        inContent ? findCooked(folders, toUtf8String(path.lexically_relative(folders.content)),
                               assets::CookedKind::Level)
                  : std::nullopt;
    setup.level = readLevel(path, guid, folders);
    if (!setup.level)
    {
        return std::nullopt; // logged
    }
    if (folders.cooked == nullptr)
    {
        std::optional<assets::SceneAsset> asset = loadFromSources(*setup.level, setup.name, folders, jobs);
        if (!asset)
        {
            return std::nullopt; // logged
        }
        for (assets::SceneImage& image : asset->images)
        {
            assets::limitSize(image.image, maxImageSize);
        }
        setup.asset = std::move(*asset);
    }
    else
    {
        std::optional<assets::CookedScene> parts =
            scene::openLevelParts(*folders.cooked, kCookedPath, *setup.level, setup.name);
        if (!parts)
        {
            return std::nullopt; // logged
        }
        setup.cooked = CookedContent{std::nullopt, setup.level, guid, std::move(*parts)};
        setup.toLoad = folders.stream;
        if (setup.toLoad)
        {
            setup.asset = setup.cooked->parts.asset;
        }
        else
        {
            std::optional<assets::SceneAsset> asset = assets::loadCookedParts(
                *folders.cooked, kCookedPath, setup.cooked->parts, setup.name, jobs, maxImageSize);
            if (!asset)
            {
                return std::nullopt; // logged
            }
            setup.asset = std::move(*asset);
        }
    }
    logInfo("Level {}, {}: {} nodes from {} models, {} in {:.0f} ms", setup.name,
            folders.cooked != nullptr ? "cooked" : "from its source", setup.level->nodes.size(),
            setup.level->models.size(), setup.toLoad ? "opened" : "read", stopwatch.elapsedMilliseconds());
    // As the lights of a scene: first in the repository, or the next build would bring the old ones back.
    std::error_code error;
    const std::filesystem::path source = folders.source / "levels" / path.filename();
    if (inContent && std::filesystem::is_regular_file(source, error))
    {
        setup.lightsSavePaths.push_back(source);
    }
    setup.lightsSavePaths.push_back(path);
    chooseStart(setup);
    return setup;
}

u64 sceneHash(const SceneSetup& setup)
{
    std::vector<std::byte> bytes;
    const auto add = [&bytes](std::span<const std::byte> part)
    {
        bytes.insert(bytes.end(), part.begin(), part.end());
    };
    add(std::as_bytes(std::span(setup.name)));
    for (const assets::Node& node : setup.asset.nodes)
    {
        add(std::as_bytes(std::span(&node.parent, 1)));
        add(std::as_bytes(std::span(node.worldTransform)));
        add(std::as_bytes(std::span(&node.mass, 1)));
        add(std::as_bytes(std::span(&node.mesh, 1)));
    }
    return hash64(bytes);
}

} // namespace kay::sandbox
