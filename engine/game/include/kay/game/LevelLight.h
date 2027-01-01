// SPDX-License-Identifier: MIT
// The light that kay-bake has computed for a level, from the files of kay-cook to the frames: the lightmaps
// of what stays still, and the probes for the rest.
#pragma once

#include <memory>
#include <string_view>

#include "kay/assets/LightProbes.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"

namespace kay::io
{
class AsyncReader;
class FileSystem;
} // namespace kay::io

namespace kay::game
{

// The light of one level at a time. Created after the Device and destroyed before it.
//
//     LevelLight light(device);
//     light.stream(reader, files, "content:/.cooked", levelGuid); // or load, which waits
//     ... at every frame, after Device::beginFrame:
//     light.update();
//     fillRenderView(scene, aspect, view);
//     light.lightInstances(view, gpuAssets);
//     renderer.addFrame(graph, output, view, gpuAssets, settings, nullptr, &light.lightmaps());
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
    void update() { m_lightmaps.update(); }

    // Something that stream has asked for is not in use yet.
    [[nodiscard]] bool isLoading() const { return m_probesAreComing || m_lightmaps.isLoading(); }
    [[nodiscard]] const render::GpuLightmaps& lightmaps() const { return m_lightmaps; }
    [[nodiscard]] const assets::LightProbes& probes() const { return *m_probes; }

    // Gives the instances of `view` their light from the probes (RenderInstance::ambientLight), each that of
    // the center of its box: those that have no lightmap, and those with a transparent part, which has none
    // even when the rest of the mesh does. The others, those that only the shadow map draws, and those far
    // from every probe are left as they are; and so are all of them without lightmaps, because then the frame
    // shows neither. `assets` has the meshes of the view. Returns how many it has lit.
    u32 lightInstances(render::RenderView& view, const render::GpuAssets& assets) const;

private:
    render::GpuLightmaps m_lightmaps;
    std::shared_ptr<const assets::LightProbes> m_probes; // never nullptr
    u32 m_probesLoading = 0;                             // the number of the last stream
    bool m_probesAreComing = false;
};

} // namespace kay::game
