// SPDX-License-Identifier: MIT
// The light that kay-bake has computed for a level, from the files of kay-cook to the frames: the lightmaps
// of what stays still, the light probes for the rest, and the reflection probes for what is shiny.
#pragma once

#include <memory>
#include <string_view>

#include "kay/assets/LightProbes.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/GpuReflections.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/rhi/Device.h"

namespace kay::io
{
class AsyncReader;
class FileSystem;
} // namespace kay::io

namespace kay::game
{

// Gives the instances of `view` their light from `probes` (RenderInstance::ambientLight), each that of the
// center of its box: those that have no lightmap, and those with a transparent part, which has none even when
// the rest of the mesh does. The others, those that only the shadow map draws, and those far from every probe
// are left as they are; and so are all of them without lightmaps, because then the frame shows neither.
// `assets` has the meshes of the view. Returns how many it has lit.
u32 lightInstances(render::RenderView& view, const render::GpuAssets& assets,
                   const render::GpuLightmaps& lightmaps, const assets::LightProbes& probes);

// The light of one level at a time. Created after the Device and destroyed before it.
//
//     LevelLight light(device);
//     light.stream(reader, files, "content:/.cooked", levelGuid); // or load, which waits
//     ... at every frame, after Device::beginFrame:
//     light.update();
//     fillRenderView(scene, aspect, view);
//     light.lightInstances(view, gpuAssets);
//     renderer.addFrame(graph, output, view, gpuAssets, settings, nullptr, light.bakedLight());
class LevelLight
{
public:
    explicit LevelLight(rhi::Device& device);
    // The requests of stream keep its address.
    LevelLight(const LevelLight&) = delete;
    LevelLight& operator=(const LevelLight&) = delete;

    // Opens the light of the level whose Guid is `level`, in `folder`, such as "content:/.cooked", and asks
    // `reader` for its images and its probes: they are used as they arrive, the lightmaps all together. Those
    // of the level before stay until then; a level that has never been through kay-bake has none, and takes
    // them away. This must outlive the requests. False, after logging why, when they cannot be opened: then
    // nothing changes.
    bool stream(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                const Guid& level);
    // The same, and waits: when it returns they are in use. Not between Device::beginFrame and endFrame.
    // False, after logging why, when something cannot be read or has no room on the GPU.
    bool load(const io::FileSystem& files, std::string_view folder, const Guid& level);
    // There is no level any more. Not between Device::beginFrame and endFrame.
    void clear();
    // Starts using what has arrived (GpuLightmaps::update). Once per frame, after Device::beginFrame.
    void update()
    {
        m_lightmaps.update();
        m_reflections.update();
    }

    // Something that stream has asked for is not in use yet.
    [[nodiscard]] bool isLoading() const
    {
        return m_probesAreComing || m_lightmaps.isLoading() || m_reflections.isLoading();
    }
    // What Renderer::addFrame takes.
    [[nodiscard]] render::BakedLight bakedLight() const { return {&m_lightmaps, &m_reflections}; }
    [[nodiscard]] const render::GpuLightmaps& lightmaps() const { return m_lightmaps; }
    [[nodiscard]] const render::GpuReflections& reflections() const { return m_reflections; }
    // Where the reflection probes are, without what they show.
    [[nodiscard]] const assets::ReflectionProbes& reflectionProbes() const { return m_reflectionProbes; }
    [[nodiscard]] const assets::LightProbes& probes() const { return *m_probes; }

    // lightInstances with the lightmaps and the light probes of the level.
    u32 lightInstances(render::RenderView& view, const render::GpuAssets& assets) const
    {
        return game::lightInstances(view, assets, m_lightmaps, *m_probes);
    }

private:
    render::GpuLightmaps m_lightmaps;
    render::GpuReflections m_reflections;
    assets::ReflectionProbes m_reflectionProbes;         // those of the last stream or load
    std::shared_ptr<const assets::LightProbes> m_probes; // never nullptr
    u32 m_probesLoading = 0;                             // the number of the last stream
    bool m_probesAreComing = false;
};

} // namespace kay::game
