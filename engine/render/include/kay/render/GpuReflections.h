// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <memory>
#include <span>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::assets
{
struct Image;
struct ReflectionProbes;
} // namespace kay::assets
namespace kay::math
{
struct Frustum;
} // namespace kay::math
namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::render
{

// The reflection probes of a level on the GPU, for the passes that light the surfaces: a cubemap for each,
// and the box inside which the surfaces reflect it. They come an image at a time while frames go on, as the
// lightmaps do (GpuLightmaps), and nothing reflects them until all of them are there:
//
//     const u32 loading = gpuReflections.begin(probes); // no texels yet
//     ... each time an image has been read:
//     gpuReflections.setImage(loading, probe, image);
//     ... at every frame, after Device::beginFrame:
//     gpuReflections.update();
//
// Those in use stay until the new ones are complete. Created after the Device and destroyed before it.
class GpuReflections
{
public:
    // The probes that one frame can use.
    static constexpr u32 kMaxVisible = 16;

    explicit GpuReflections(rhi::Device& device);
    // Destroys the cubemaps; the device lets them go once the GPU has finished with them.
    ~GpuReflections();
    GpuReflections(GpuReflections&& other) noexcept;
    GpuReflections& operator=(GpuReflections&& other) noexcept;
    GpuReflections(const GpuReflections&) = delete;
    GpuReflections& operator=(const GpuReflections&) = delete;

    // Makes room for `probes`, in which assets::findProblem finds nothing, and returns the number to give to
    // setImage. What an earlier begin still waits for is given up. Without probes there is nothing to wait
    // for: from the next update on there are none. Never waits.
    u32 begin(const assets::ReflectionProbes& probes);
    // Gives the image of the probe number `probe` (assets::ReflectionProbe::image). It goes to the GPU in the
    // next frames, and stays in memory until then. nullptr, for one that could not be read, or another image
    // than it should be, which is logged: the probes in use stay, and the others of this begin are for
    // nothing. Those of an earlier begin are ignored.
    void setImage(u32 loading, u32 probe, std::shared_ptr<const assets::Image> image);
    // Starts using the probes that are complete. Once per frame, after Device::beginFrame and before the
    // frame is drawn. When nothing is loading it costs nothing.
    void update();
    // Returns when what has been given is on the GPU, and in use if it is complete. Not between beginFrame
    // and endFrame.
    void waitForUploads();

    // Some probes are on their way: images to be given, or to reach the GPU.
    [[nodiscard]] bool isLoading() const;
    // There are none to reflect.
    [[nodiscard]] bool isEmpty() const;

    // For LightingPass: writes into `out`, as shaders/common/reflections.slang reads them
    // (GpuReflectionProbe), the probes whose boxes `frustum` meets, the smallest first, because a pixel in
    // two boxes takes the smaller. Of more than kMaxVisible, the nearest to `eye`. Returns how many.
    u32 writeVisible(const math::Frustum& frustum, const math::Vec3& eye, std::span<std::byte> out) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
