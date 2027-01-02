// SPDX-License-Identifier: MIT
#pragma once

// Shows what changes in the content while the sandbox runs. When a source is saved, kay-cook makes its files
// again, in a program of its own, and the images and the materials that have changed take the place of those
// on the GPU, while the frames go on. For who works on the content: what F5 does for the shaders. Compiled
// into the tests too (tests/sandbox/).

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "SceneSetup.h"
#include "kay/assets/CookedFile.h"
#include "kay/core/Guid.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"
#include "kay/platform/FileWatcher.h"
#include "kay/platform/Process.h"
#include "kay/render/GpuAssets.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::game
{
class TextureStreamer;
} // namespace kay::game

namespace kay::sandbox
{

// Who makes the cooked files again.
struct ContentSources
{
    std::filesystem::path folder;       // the sources, watched with the folders inside it
    std::filesystem::path cookedFolder; // where the files that the sandbox reads are
    std::filesystem::path cooker;       // the program kay-cook
};

// Of one asset on the GPU. The file system, the job system and the GpuAssets must outlive it.
//
//     ContentReloader reloader(files, jobs, gpuAssets);
//     reloader.start("content:/.cooked", content, gpuAssets.assetOf(firstMesh), maxImageSize);
//     reloader.watch(sources);
//     ... at every iteration of the frame loop, after Device::beginFrame:
//     reloader.update(maxImageSize);
class ContentReloader
{
public:
    ContentReloader(const io::FileSystem& files, JobSystem& jobs, render::GpuAssets& assets);

    // From now on the images and the materials of `asset` follow the files of `content`, in `folder`, of
    // which it is made. Its images have been loaded, or are being loaded, with `maxImageSize`.
    void start(std::string_view folder, CookedContent content, u32 asset, u32 maxImageSize);
    // Also the light of the level, which is in `light` or on its way there: when kay-bake makes other
    // lightmaps and probes, they take its place. After start, for a level of the content; `light` must
    // outlive this.
    void followLight(game::LevelLight& light);
    // The images are those of `textures`, which gets the new ones and the new materials, and decides their
    // size: `maxImageSize` says nothing any more. After start; `textures` must outlive this.
    void followTextures(game::TextureStreamer& textures) { m_textures = &textures; }
    // Starts to watch the sources. False, after logging why, when they cannot be: then nothing is made again.
    bool watch(ContentSources sources);
    [[nodiscard]] bool isWatching() const { return m_watcher.has_value(); }

    // Once per iteration, after Device::beginFrame, whether it draws or not. What has changed is loaded once
    // the asset itself has been. With another `maxImageSize` than the last, all the images are loaded again.
    void update(u32 maxImageSize);

    // Nothing is being made or loaded, and no change is waiting.
    [[nodiscard]] bool isIdle() const;
    // How many times something has been loaded again.
    [[nodiscard]] u32 reloadCount() const { return m_reloads; }
    // What the last reload did, or what is wrong; empty before the first.
    [[nodiscard]] const std::string& status() const { return m_status; }

    // The section "Content" of the panel, in the current ImGui window: the last reloads, and what kay-cook
    // says when it fails.
    void drawPanelSection() const;

private:
    // The lines that the panel shows.
    static constexpr usize kMaxHistory = 6;

    // When the cooked lightmaps and the cooked probes of the level, those of the light and those of the
    // reflections, were written.
    using LightTimes = std::array<std::optional<std::filesystem::file_time_type>, 3>;

    void say(std::string status);
    void startCooking();
    void finishCooking();
    // Loads what has another file than the one in use.
    void loadChanges();
    void loadScene();
    void loadImage(u32 index);
    void finishLoading();
    [[nodiscard]] LightTimes lightTimes() const;
    [[nodiscard]] std::optional<std::filesystem::file_time_type> fileTime(const Guid& guid,
                                                                          assets::CookedKind kind) const;

    const io::FileSystem& m_files;
    render::GpuAssets& m_assets;
    game::LevelLight* m_light = nullptr;         // with followLight
    game::TextureStreamer* m_textures = nullptr; // with followTextures

    std::string m_folder;
    CookedContent m_content;
    u32 m_asset = 0; // 0: start has not been called
    u32 m_maxImageSize = 0;
    // When the files in use were written: kay-cook writes only those that change.
    std::vector<Guid> m_scenes; // cookedScenes of m_content
    std::vector<std::optional<std::filesystem::file_time_type>> m_sceneTimes;
    std::vector<std::optional<std::filesystem::file_time_type>> m_meshTimes;
    std::vector<std::optional<std::filesystem::file_time_type>> m_imageTimes;
    LightTimes m_lightTimes;

    ContentSources m_sources;
    std::optional<platform::FileWatcher> m_watcher;
    std::optional<platform::Process> m_cooking;
    bool m_sourcesChanged = false; // since the last cooking started
    bool m_filesChanged = false;   // the cooked ones, perhaps: loadChanges looks
    bool m_loading = false;
    u32 m_loadedImages = 0;
    u32 m_failedImages = 0;  // of those
    u32 m_awaitedImages = 0; // that m_textures is reading
    bool m_loadedMaterials = false;
    bool m_loadedLight = false;
    Stopwatch m_stopwatch; // since the change that is being made or loaded
    f64 m_cookingMilliseconds = 0.0;

    u32 m_reloads = 0;
    std::string m_status;
    std::string m_errors; // of the last cooking, when it failed
    std::vector<std::string> m_history;

    io::AsyncReader m_reader; // last: its requests use the rest
};

} // namespace kay::sandbox
