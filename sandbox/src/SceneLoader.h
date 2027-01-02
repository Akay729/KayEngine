// SPDX-License-Identifier: MIT
#pragma once

// How the sandbox loads a cooked scene while the frames go on: the files come from the disk with
// io::AsyncReader, the job system decodes them, and render::GpuAssets takes them to the GPU a little at every
// frame. Compiled into the tests too (tests/sandbox/).

#include <optional>
#include <string_view>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/core/Guid.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"
#include "kay/io/AsyncReader.h"
#include "kay/render/GpuAssets.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::game
{
class TextureStreamer;
} // namespace kay::game

namespace kay::sandbox
{

// What the frames drawn during a loading took: where a stutter shows.
struct LoadingTimes
{
    f64 milliseconds = 0.0; // from SceneLoader::start until everything was on the GPU
    u32 frames = 0;         // drawn meanwhile
    f64 medianFrame = 0.0;  // milliseconds between one and the next
    f64 longestFrame = 0.0;
};

// Loads one scene. The file system, the job system and the GpuAssets must outlive it.
//
//     SceneLoader loader(files, jobs, gpuAssets);
//     const u32 firstMesh = loader.start("content:/.cooked", scene); // openCookedScene has read it
//     ... at every iteration of the frame loop, after Device::beginFrame:
//     loader.update();
class SceneLoader
{
public:
    // While the meshes and the images that wait for the GPU take more than this, no other file is taken. The
    // files being read and decoded take as much, at most: two frames of uploads. With more, all the threads
    // would decode at once what the GPU takes much later, and slow down the one that draws.
    static constexpr usize kMaxWaitingBytes = 16 * 1024 * 1024;

    SceneLoader(const io::FileSystem& files, JobSystem& jobs, render::GpuAssets& assets);

    // Asks for the meshes and the images of `scene`, in `folder`, and returns at once the number of its first
    // mesh (scene::AssetPlacement::firstMesh). Once. With `textures` the images are its own (addScene), and
    // the program calls its update too: the loading ends when their small levels are there.
    [[nodiscard]] u32 start(std::string_view folder, const assets::CookedScene& scene,
                            u32 maxImageSize = assets::kAnyImageSize,
                            game::TextureStreamer* textures = nullptr);
    // Asks for the light of the level whose Guid is `level` too (game::LevelLight::stream): `light`, which
    // must outlive this, gets it during the same updates. After start.
    void startLight(std::string_view folder, const Guid& level, game::LevelLight& light);
    // Takes what has been read, and sends it to the GPU (GpuAssets::update): once per iteration, after
    // Device::beginFrame, whether it draws or not. When the last piece is there it logs what the loading
    // took.
    void update();
    // The milliseconds between a frame drawn during the loading and the one before.
    void addFrameTime(f64 milliseconds);

    [[nodiscard]] bool isDone() const { return m_times.has_value(); }
    // Once it is done.
    [[nodiscard]] const std::optional<LoadingTimes>& times() const { return m_times; }
    [[nodiscard]] render::LoadingProgress progress() const { return m_assets.loadingProgress(); }

    // A bar with the progress, in the current ImGui window; nothing once it is done.
    void drawPanelSection() const;

private:
    const io::FileSystem& m_files;
    render::GpuAssets& m_assets;
    game::LevelLight* m_light = nullptr; // with startLight
    // Declared after everything that its requests use, so that it goes first.
    Stopwatch m_stopwatch;
    std::vector<f64> m_frameTimes;
    std::optional<LoadingTimes> m_times;
    io::AsyncReader m_reader;
};

} // namespace kay::sandbox
