// SPDX-License-Identifier: MIT
// The textures of the cooked scenes, of which only the levels that the image needs are on the GPU: between
// the files of kay-cook, the scene, which says how near each object is, and render::GpuAssets.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/io/AsyncReader.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/TextureResidency.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"

namespace kay::game
{

// Loads first the small levels of every image, which stay on the GPU, then the larger ones of the textures
// that are near the camera, within RenderSettings::textureBudgetMiB (render::TextureResidency decides).
// Created after the Device and the GpuAssets, and destroyed before them.
//
//     TextureStreamer textures(device, files, jobs, gpuAssets);
//     const render::LoadingAsset loading = gpuAssets.beginAsset(cooked.asset);
//     ... the program reads the meshes (assets::streamCookedScene, without a function for the images) ...
//     textures.addScene("content:/.cooked", cooked, loading);
//     ... at every iteration, after Device::beginFrame:
//     textures.update();
//     ... and when the frame is drawn, once the scene is up to date and `view` has its camera:
//     textures.follow(scene, view.camera, height, settings, &visibleCells);
class TextureStreamer
{
public:
    // How many objects a frame looks at: a large scene takes several frames to go through.
    static constexpr u32 kObjectsPerFrame = 512;
    // How often it starts again from the first one.
    static constexpr f64 kSecondsBetweenPlans = 0.1;

    TextureStreamer(rhi::Device& device, const io::FileSystem& files, JobSystem& jobs,
                    render::GpuAssets& assets);
    // Its requests keep its address.
    TextureStreamer(const TextureStreamer&) = delete;
    TextureStreamer& operator=(const TextureStreamer&) = delete;

    // Asks for the small levels of the images of `scene`, a scene of `folder` that `asset` has made room for:
    // GpuAssets::loadingProgress counts them.
    void addScene(std::string_view folder, const assets::CookedScene& scene,
                  const render::LoadingAsset& asset);
    // The file of an image of GpuAssets' `asset` is another: reads it again, and then calls `done` with
    // whether it could, once; the one that is there stays until then, or for good. False, without calling
    // anything, when the asset is not one of addScene.
    bool reloadImage(u32 asset, u32 index, std::function<void(bool succeeded)> done);
    // The materials of GpuAssets' `asset` are others (GpuAssets::setMaterials).
    void setMaterials(u32 asset, std::span<const assets::Material> materials);

    // Gives what has been read to the GPU, and starts using what is there (GpuAssets::update). Once per
    // iteration, after Device::beginFrame, whether it draws or not.
    void update();
    // Looks at how large the objects are in an image `height` pixels high, a few at a time, and asks for the
    // levels that are missing. `visible` as for fillRenderView. Without RenderSettings::textureStreaming
    // it asks for everything.
    void follow(const scene::Scene& scene, const render::RenderCamera& camera, u32 height,
                const render::RenderSettings& settings, const scene::VisibleCells* visible = nullptr);

    // Nothing is being read, and the last look at the scene asked for nothing more.
    [[nodiscard]] bool isSettled() const;
    [[nodiscard]] render::TextureResidencyStats stats() const { return m_residency.stats(); }
    // The level from which an image of `asset` is on the GPU; nullopt until its file has been read.
    [[nodiscard]] std::optional<u32> residentLevel(u32 asset, u32 index) const;

private:
    enum class ImageState : u8
    {
        Absent, // its file could not be read
        ReadingStart,
        StartingUp, // the small levels are on their way to the GPU
        Resting,
        ReadingLevels,
        Changing, // the texture with other levels is on its way to the GPU
    };
    struct Image
    {
        Guid guid;
        std::string name;
        ImageState state = ImageState::Absent;
        std::optional<u32> texture; // in m_residency, once its small levels are in use
        // Of the file, and the level from which the start has it: from StartingUp on.
        assets::Ktx2Layout layout;
        u32 tail = 0;
        rhi::TextureHandle replaced; // what it has on the GPU while it changes
        bool isUnreadable = false;   // the levels that it was to change to
        // Its file has changed: read its start again as soon as nothing else is running, then call this.
        bool isOutdated = false;
        std::function<void(bool)> reloaded;
    };
    // A texture of a part of a mesh.
    struct Use
    {
        u32 image = 0;
        f32 density = 0.0f; // MeshPart::uvDensity
    };
    struct Part
    {
        math::Aabb bounds;
        u32 firstUse = 0;
        u32 useCount = 0;
    };
    struct Mesh
    {
        u32 firstPart = 0;
        u32 partCount = 0;
        bool known = false; // its parts are on the GPU, and the two numbers say where they are
    };
    struct Asset
    {
        render::LoadingAsset loading;
        std::string folder;
        std::vector<Image> images;
        std::vector<assets::Material> materials;
        std::vector<Mesh> meshes;
        std::vector<Part> parts;
        std::vector<Use> uses;
    };
    struct ImageId
    {
        u32 asset = 0; // in m_assets
        u32 image = 0;
    };
    // What follow needs of the camera.
    struct Eye;

    // In m_assets, for a number of GpuAssets; nullopt when addScene has not had it.
    [[nodiscard]] std::optional<u32> findAsset(u32 asset) const;
    [[nodiscard]] Image& imageOf(const ImageId& id) { return m_assets[id.asset].images[id.image]; }
    void readStart(const ImageId& id);
    void readLevels(const ImageId& id, u32 level);
    // What the GPU has done with an image that was on its way.
    void checkArrival(const ImageId& id);
    void endReload(Image& image, bool succeeded);
    // The parts of a mesh, by its number in the asset: none until it is on the GPU.
    [[nodiscard]] std::span<const Part> partsOf(Asset& asset, u32 mesh);
    void look(scene::Entity entity, const scene::MeshInstance& instance, const scene::Scene& scene,
              const Eye& eye, const scene::VisibleCells* visible);
    [[nodiscard]] render::TextureLimits limits(const render::RenderSettings& settings);

    rhi::Device& m_device;
    render::GpuAssets& m_gpu;
    std::vector<Asset> m_assets;
    std::vector<ImageId> m_textures; // one for each texture of m_residency
    std::vector<ImageId> m_running;  // the images that are neither Absent nor Resting
    render::TextureResidency m_residency;
    Stopwatch m_clock;
    f64 m_nextLook = 0.0;
    u32 m_nextObject = 0;
    u64 m_automaticBudget = 0;
    bool m_planIsOld = true; // something has changed since the last plan, or because of it
    // Last, so that it goes first: its requests use the rest.
    io::AsyncReader m_reader;
};

} // namespace kay::game
