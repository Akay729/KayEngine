// SPDX-License-Identifier: MIT
#include "ContentReloader.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <memory>
#include <utility>

#include <imgui.h>

#include "SceneLoader.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/LevelLight.h"
#include "kay/game/TextureStreamer.h"

namespace kay::sandbox
{
namespace
{

constexpr f32 kErrorsHeight = 120.0f; // of what kay-cook says, in the panel

} // namespace

ContentReloader::ContentReloader(const io::FileSystem& files, JobSystem& jobs, render::GpuAssets& assets)
    : m_files(files), m_assets(assets), m_reader(files, jobs, {SceneLoader::kMaxWaitingBytes})
{
}

std::optional<std::filesystem::file_time_type> ContentReloader::fileTime(const Guid& guid,
                                                                         assets::CookedKind kind) const
{
    const std::optional<io::FileInfo> info =
        m_files.info(std::format("{}/{}", m_folder, assets::cookedFileName(guid, kind)));
    return info ? std::optional(info->modified) : std::nullopt;
}

void ContentReloader::start(std::string_view folder, CookedContent content, u32 asset, u32 maxImageSize)
{
    m_folder = folder;
    m_content = std::move(content);
    m_asset = asset;
    m_maxImageSize = maxImageSize;
    m_scenes = cookedScenes(m_content);
    for (const Guid& scene : m_scenes)
    {
        m_sceneTimes.push_back(fileTime(scene, assets::CookedKind::Scene));
    }
    for (const Guid& mesh : m_content.parts.meshes)
    {
        m_meshTimes.push_back(fileTime(mesh, assets::CookedKind::Mesh));
    }
    for (const Guid& image : m_content.parts.images)
    {
        m_imageTimes.push_back(fileTime(image, assets::CookedKind::Image));
    }
}

ContentReloader::LightTimes ContentReloader::lightTimes() const
{
    const Guid& level = *m_content.levelGuid;
    return {fileTime(assets::cookedLightmapsGuid(level), assets::CookedKind::Lightmaps),
            fileTime(assets::cookedLightProbesGuid(level), assets::CookedKind::LightProbes),
            fileTime(assets::cookedReflectionsGuid(level), assets::CookedKind::Reflections)};
}

void ContentReloader::followLight(game::LevelLight& light)
{
    KAY_ASSERT(m_content.levelGuid.has_value());
    m_light = &light;
    m_lightTimes = lightTimes();
}

bool ContentReloader::watch(ContentSources sources)
{
    m_sources = std::move(sources);
    m_watcher = platform::FileWatcher::create(m_sources.folder);
    if (!m_watcher)
    {
        return false; // create has logged why
    }
    logInfo("Watching {}: what changes is cooked and loaded again", toUtf8String(m_sources.folder));
    return true;
}

bool ContentReloader::isIdle() const
{
    return !m_cooking && !m_sourcesChanged && !m_filesChanged && !m_loading;
}

void ContentReloader::say(std::string status)
{
    m_status = std::move(status);
    if (m_history.size() == kMaxHistory)
    {
        m_history.erase(m_history.begin());
    }
    m_history.push_back(m_status);
}

void ContentReloader::update(u32 maxImageSize)
{
    if (m_watcher)
    {
        const std::vector<std::filesystem::path> changes = m_watcher->update();
        for (const std::filesystem::path& change : changes)
        {
            logDebug("Changed: {}", toUtf8String(change));
        }
        m_sourcesChanged = m_sourcesChanged || !changes.empty();
        if (m_sourcesChanged && !m_cooking)
        {
            startCooking();
        }
        if (m_cooking && m_cooking->poll())
        {
            finishCooking();
        }
    }
    // The SceneLoader first: until the asset is there it has nothing to replace.
    if (m_asset == 0 || (!m_loading && !m_assets.loadingProgress().isDone()))
    {
        return;
    }
    if (!m_loading)
    {
        if (maxImageSize != m_maxImageSize && m_textures == nullptr)
        {
            m_maxImageSize = maxImageSize;
            std::ranges::fill(m_imageTimes, std::nullopt); // no file is the one in use
            m_filesChanged = true;
            m_cookingMilliseconds = 0.0;
            m_stopwatch.reset();
        }
        if (std::exchange(m_filesChanged, false))
        {
            loadChanges();
        }
    }
    if (m_loading)
    {
        if (m_assets.loadingProgress().waitingBytes < SceneLoader::kMaxWaitingBytes)
        {
            m_reader.update();
        }
        finishLoading();
    }
    m_assets.update();
    if (m_light != nullptr)
    {
        m_light->update();
    }
}

void ContentReloader::startCooking()
{
    m_sourcesChanged = false;
    m_stopwatch.reset();
    const std::array<std::string, 3> arguments = {
        toUtf8String(m_sources.cooker), toUtf8String(m_sources.folder), toUtf8String(m_sources.cookedFolder)};
    m_cooking = platform::Process::start(arguments);
    if (!m_cooking)
    {
        say("Cannot run kay-cook: see the log");
    }
}

void ContentReloader::finishCooking()
{
    m_cookingMilliseconds = m_stopwatch.elapsedMilliseconds();
    const int exitCode = m_cooking->exitCode();
    m_errors.clear();
    if (exitCode == 0)
    {
        logDebug("kay-cook:\n{}", m_cooking->output());
    }
    else
    {
        logError("kay-cook failed (exit code {}):\n{}", exitCode, m_cooking->output());
        say(std::format("kay-cook failed (exit code {}): what it could not make stays as it was", exitCode));
        m_errors = m_cooking->output();
    }
    m_cooking.reset();
    m_filesChanged = true; // also after a failure, which may be of another source
}

void ContentReloader::loadChanges()
{
    KAY_PROFILE_ZONE("Load changed content");
    m_loadedImages = 0;
    m_failedImages = 0;
    m_loadedMaterials = false;
    m_loadedLight = false;
    bool sceneChanged = false;
    for (usize i = 0; i < m_scenes.size(); ++i)
    {
        const auto time = fileTime(m_scenes[i], assets::CookedKind::Scene);
        sceneChanged = sceneChanged || time != m_sceneTimes[i];
        m_sceneTimes[i] = time;
    }
    if (sceneChanged)
    {
        loadScene();
    }
    for (u32 i = 0; i < m_imageTimes.size(); ++i)
    {
        const auto time = fileTime(m_content.parts.images[i], assets::CookedKind::Image);
        if (time && time != m_imageTimes[i])
        {
            m_imageTimes[i] = time;
            loadImage(i);
        }
    }
    if (m_light != nullptr)
    {
        const LightTimes times = lightTimes();
        if (times != m_lightTimes)
        {
            m_lightTimes = times;
            m_loadedLight = m_light->stream(m_reader, m_files, m_folder, *m_content.levelGuid);
        }
    }
    m_loading = m_loadedImages > 0 || m_loadedMaterials || m_loadedLight;
}

void ContentReloader::loadScene()
{
    std::optional<assets::CookedScene> scene = openCookedParts(m_files, m_folder, m_content);
    if (!scene)
    {
        say("The scene cannot be read again: see the log");
        return;
    }
    assets::CookedScene& old = m_content.parts;
    // The parts that are drawn have their places on the GPU and in the scene: another list needs a new start.
    bool sameNodes = scene->meshes == old.meshes && scene->asset.nodes == old.asset.nodes &&
                     scene->asset.lights == old.asset.lights && scene->asset.cells == old.asset.cells &&
                     scene->asset.portals == old.asset.portals;
    for (usize i = 0; i < m_meshTimes.size() && sameNodes; ++i)
    {
        sameNodes = fileTime(old.meshes[i], assets::CookedKind::Mesh) == m_meshTimes[i];
    }
    const bool sameLists =
        scene->images == old.images && scene->asset.materials.size() == old.asset.materials.size();
    if (!sameNodes || !sameLists)
    {
        logWarn("The {} of the scene have changed: start the sandbox again to see them",
                sameLists ? "meshes, the nodes or the lights" : "lists of the materials or of the images");
        say(std::format("Start again to see the new {}",
                        sameLists ? "meshes, nodes or lights" : "materials and images"));
    }
    if (sameLists && scene->asset.materials != old.asset.materials)
    {
        m_assets.setMaterials(m_asset, scene->asset.materials);
        if (m_textures != nullptr)
        {
            m_textures->setMaterials(m_asset, scene->asset.materials);
        }
        old.asset.materials = std::move(scene->asset.materials);
        m_loadedMaterials = true;
    }
}

void ContentReloader::loadImage(u32 index)
{
    ++m_loadedImages;
    if (m_textures != nullptr && m_textures->reloadImage(m_asset, index,
                                                         [this](bool succeeded)
                                                         {
                                                             --m_awaitedImages;
                                                             m_failedImages += succeeded ? 0 : 1;
                                                         }))
    {
        ++m_awaitedImages;
        return;
    }
    // Nothing, when it cannot be read: the one that is there stays.
    assets::streamCookedImage(
        m_reader, m_folder, m_content.parts.images[index], m_content.parts.asset.images[index].name,
        [this, index](std::shared_ptr<const assets::SceneImage> image)
        {
            if (image == nullptr)
            {
                ++m_failedImages;
            }
            m_assets.addImage(m_asset, index, std::move(image));
        },
        m_maxImageSize);
}

void ContentReloader::finishLoading()
{
    if (m_awaitedImages > 0 || m_reader.pendingCount() > 0 || !m_assets.loadingProgress().isDone() ||
        (m_light != nullptr && m_light->isLoading()))
    {
        return;
    }
    m_loading = false;
    ++m_reloads;
    std::string what = m_loadedImages > 0
                           ? std::format("{} image{}", m_loadedImages, m_loadedImages > 1 ? "s" : "")
                           : std::string();
    if (m_loadedMaterials)
    {
        what += what.empty() ? "the materials" : " and the materials";
    }
    if (m_loadedLight)
    {
        what += what.empty() ? "the baked light" : " and the baked light";
    }
    const f64 milliseconds = m_stopwatch.elapsedMilliseconds();
    logInfo("Loaded again: {} in {:.0f} ms, of which kay-cook {:.0f}", what, milliseconds,
            m_cookingMilliseconds);
    say(std::format("{} in {:.1f} s", what, milliseconds / 1000.0));
    if (m_failedImages > 0)
    {
        logError("{} of the images could not be read, and stay as they were: see above", m_failedImages);
        say(std::format("{} of the images could not be read: see the log", m_failedImages));
    }
}

void ContentReloader::drawPanelSection() const
{
    if (!ImGui::CollapsingHeader("Content", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    if (m_cooking)
    {
        ImGui::Text("Cooking... %.1f s", m_stopwatch.elapsedSeconds());
    }
    else if (m_loading)
    {
        ImGui::TextUnformatted("Loading what has changed...");
    }
    else
    {
        ImGui::TextUnformatted(m_watcher ? "Watching the sources" : "The sources are not watched");
    }
    for (auto line = m_history.rbegin(); line != m_history.rend(); ++line)
    {
        ImGui::BulletText("%s", line->c_str());
    }
    if (!m_errors.empty())
    {
        ImGui::BeginChild("kay-cook output", ImVec2(0.0f, kErrorsHeight), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(m_errors.data(), m_errors.data() + m_errors.size());
        ImGui::EndChild();
    }
}

} // namespace kay::sandbox
