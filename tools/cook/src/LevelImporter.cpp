// SPDX-License-Identifier: MIT
#include "LevelImporter.h"

#include <format>
#include <optional>
#include <string_view>

#include "AssetMeta.h"
#include "SceneSettings.h"
#include "kay/assets/CookedFile.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/import/Gltf.h"
#include "kay/import/LevelImport.h"
#include "kay/import/LightsFile.h"
#include "kay/io/FileSystem.h"
#include "kay/scene/Level.h"

namespace kay::cook
{
namespace
{

// "scenes/room" for "scenes/room.glb".
[[nodiscard]] std::string withoutExtension(std::string_view path)
{
    return std::string(path.substr(0, path.rfind('.')));
}

[[nodiscard]] std::optional<import::GltfFile> read(const io::FileSystem& files, const std::string& path)
{
    const std::optional<std::filesystem::path> native = files.nativePath(path);
    return native ? import::readGltf(*native) : std::nullopt; // both have logged why
}

} // namespace

bool importLevel(const LevelImportOptions& options)
{
    io::FileSystem files;
    if (!files.mount("content", options.contentFolder, io::MountAccess::ReadWrite))
    {
        return false; // logged
    }
    const std::string source = std::format("content:/{}", options.scene);
    const std::string name = withoutExtension(options.scene);
    const std::string target =
        options.level.empty()
            ? std::format("content:/levels/{}{}", name.substr(name.rfind('/') + 1), scene::kLevelFileSuffix)
            : std::format("content:/{}", options.level);
    if (!target.ends_with(scene::kLevelFileSuffix))
    {
        logError("{}: the name of a level ends with {}", target, scene::kLevelFileSuffix);
        return false;
    }
    if (files.info(target) && !options.replace)
    {
        logError("{} is there already: --force writes it again, and what was changed in it is lost", target);
        return false;
    }
    if (!files.info(source))
    {
        logError("There is no {}", source); // before its .meta file is made
        return false;
    }
    const std::optional<AssetMeta> meta = loadOrCreateMeta(files, source, assets::CookedKind::Scene);
    std::optional<import::GltfFile> gltf = meta ? read(files, source) : std::nullopt;
    if (!gltf || !applySettings(gltf->asset, *meta, options.scene))
    {
        return false; // logged
    }
    scene::Level level = import::levelFromScene(gltf->asset, gltf->poses, {meta->guid, options.scene});
    const std::string lightsPath = withoutExtension(source) + std::string(import::kLightsFileSuffix);
    if (files.info(lightsPath))
    {
        const std::optional<import::GltfFile> lights = read(files, lightsPath);
        if (!lights)
        {
            return false; // logged
        }
        import::replaceLights(level, lights->asset, lights->poses);
    }
    const std::optional<std::string> text = scene::levelToText(level);
    if (!text || !files.writeTextAtomic(target, *text) ||
        !loadOrCreateMeta(files, target, assets::CookedKind::Level))
    {
        return false; // logged
    }
    logInfo("{}: {} nodes, {} cells and {} portals from {}", target, level.nodes.size(), level.cells.size(),
            level.portals.size(), options.scene);
    return true;
}

} // namespace kay::cook
