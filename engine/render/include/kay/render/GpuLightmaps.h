// SPDX-License-Identifier: MIT
#pragma once

#include <memory>

#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/core/Types.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// Which of the two images of an assets::LightmapPage.
enum class LightmapImage : u8
{
    Light,     // assets::LightmapPage::light: PixelFormat::Bc6h
    Direction, // assets::LightmapPage::direction: PixelFormat::Bc7
};

// The lightmaps of a level on the GPU, for the pass "GBuffer": the textures of their pages, and a table that
// says where each object has its own. The instances of a RenderView name theirs with
// RenderInstance::lightmap.
//
// They come a page at a time while frames go on, and light nothing until all of them are there:
//
//     const u32 loading = gpuLightmaps.begin(lightmaps); // no texels yet
//     ... each time an image has been read:
//     gpuLightmaps.setImage(loading, page, LightmapImage::Light, image);
//     ... at every frame, after Device::beginFrame:
//     gpuLightmaps.update();
//
// Others can come later, for a program that computes them again: those in use are drawn until the new ones
// are complete. Created after the Device and destroyed before it.
class GpuLightmaps
{
public:
    explicit GpuLightmaps(rhi::Device& device);
    // Destroys the textures and the table; the device lets them go once the GPU has finished with them.
    ~GpuLightmaps();
    GpuLightmaps(GpuLightmaps&& other) noexcept;
    GpuLightmaps& operator=(GpuLightmaps&& other) noexcept;
    GpuLightmaps(const GpuLightmaps&) = delete;
    GpuLightmaps& operator=(const GpuLightmaps&) = delete;

    // Makes room for `lightmaps`, in which assets::findProblem finds nothing, and returns the number to give
    // to setImage. What an earlier begin still waits for is given up. Without pages there is nothing to wait
    // for: from the next update on there are no lightmaps. Never waits.
    u32 begin(const assets::Lightmaps& lightmaps);
    // Gives an image of the page number `page`, with one level, as large as the page and in the format of
    // `which`. It goes to the GPU in the next frames, and stays in memory until then. nullptr, for one that
    // could not be read, or another image than it should be, which is logged: the lightmaps in use stay, and
    // the others of this begin are for nothing. Those of an earlier begin are ignored.
    void setImage(u32 loading, u32 page, LightmapImage which, std::shared_ptr<const assets::Image> image);
    // Starts using the lightmaps that are complete. Once per frame, after Device::beginFrame and before the
    // frame is drawn. When nothing is loading it costs nothing.
    void update();
    // Returns when what has been given is on the GPU, and in use if it is complete. Not between beginFrame
    // and endFrame.
    void waitForUploads();

    // Some lightmaps are on their way: images to be given, or to reach the GPU.
    [[nodiscard]] bool isLoading() const;
    // There are none to draw.
    [[nodiscard]] bool isEmpty() const;
    // Where the lightmap of an object is in the table, for the shaders: `node` is
    // assets::LightmapPlace::node. 0 for one that has none, and for the node 0.
    [[nodiscard]] u32 find(u32 node) const;
    // The table: LightmapPlace in shaders/common/lightmap.slang. Invalid without lightmaps.
    [[nodiscard]] rhi::BufferHandle places() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
