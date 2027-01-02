// SPDX-License-Identifier: MIT
#include "SceneLoader.h"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <utility>

#include <imgui.h>

#include "kay/core/Log.h"
#include "kay/game/LevelLight.h"
#include "kay/game/TextureStreamer.h"

namespace kay::sandbox
{

SceneLoader::SceneLoader(const io::FileSystem& files, JobSystem& jobs, render::GpuAssets& assets)
    : m_files(files), m_assets(assets), m_reader(files, jobs, {kMaxWaitingBytes})
{
}

u32 SceneLoader::start(std::string_view folder, const assets::CookedScene& scene, u32 maxImageSize,
                       game::TextureStreamer* textures)
{
    m_stopwatch.reset();
    m_frameTimes.reserve(1024);
    const render::LoadingAsset loading = m_assets.beginAsset(scene.asset);
    assets::CookedSceneReceiver receiver;
    receiver.mesh = [this, asset = loading.id](u32 index, std::shared_ptr<const assets::SceneMesh> mesh)
    {
        m_assets.addMesh(asset, index, std::move(mesh));
    };
    if (textures != nullptr)
    {
        textures->addScene(folder, scene, loading);
    }
    else
    {
        receiver.image =
            [this, asset = loading.id](u32 index, std::shared_ptr<const assets::SceneImage> image)
        {
            m_assets.addImage(asset, index, std::move(image));
        };
    }
    assets::streamCookedScene(m_reader, folder, scene, std::move(receiver), maxImageSize);
    return loading.firstMesh;
}

void SceneLoader::startLight(std::string_view folder, const Guid& level, game::LevelLight& light)
{
    m_light = &light;
    light.stream(m_reader, m_files, folder, level); // on failure the level has none
}

void SceneLoader::update()
{
    if (isDone())
    {
        return;
    }
    if (progress().waitingBytes < kMaxWaitingBytes)
    {
        m_reader.update();
    }
    m_assets.update();
    if (m_light != nullptr)
    {
        m_light->update();
    }
    const render::LoadingProgress now = progress();
    if (!now.isDone() || (m_light != nullptr && m_light->isLoading()))
    {
        return;
    }
    LoadingTimes times;
    times.milliseconds = m_stopwatch.elapsedMilliseconds();
    times.frames = static_cast<u32>(m_frameTimes.size());
    if (!m_frameTimes.empty())
    {
        std::ranges::sort(m_frameTimes);
        times.medianFrame = m_frameTimes[m_frameTimes.size() / 2];
        times.longestFrame = m_frameTimes.back();
    }
    m_times = times;
    logInfo(
        "Scene loaded in {:.0f} ms, {:.1f} MiB from the disk: {} meshes and images; {} frames meanwhile, one "
        "every {:.1f} ms (median), the longest {:.1f} ms",
        times.milliseconds, static_cast<f64>(m_reader.stats().storedBytes) / (1024.0 * 1024.0), now.ready,
        times.frames, times.medianFrame, times.longestFrame);
    if (now.failed > 0)
    {
        logError("{} meshes or images of the scene are missing: see above", now.failed);
    }
}

void SceneLoader::addFrameTime(f64 milliseconds)
{
    if (!isDone())
    {
        m_frameTimes.push_back(milliseconds);
    }
}

void SceneLoader::drawPanelSection() const
{
    if (isDone())
    {
        return;
    }
    const render::LoadingProgress now = progress();
    std::array<char, 64> label{};
    const auto end = std::format_to_n(label.data(), label.size() - 1, "Loading: {} of {}",
                                      now.ready + now.failed, now.total);
    *end.out = '\0';
    const f32 fraction =
        now.total > 0 ? static_cast<f32>(now.ready + now.failed) / static_cast<f32>(now.total) : 1.0f;
    ImGui::ProgressBar(fraction, ImVec2(-1.0f, 0.0f), label.data());
}

} // namespace kay::sandbox
