// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// The jitter of the projection, for the TAA: one position a frame among these many, then again.
inline constexpr u32 kJitterSampleCount = 8;
// The positions for an image of `size` pixels that the TAA brings to `output` pixels: kJitterSampleCount for
// each pixel of the output that a pixel of the image covers, so that every one gets as many.
[[nodiscard]] u32 jitterSampleCount(platform::Extent2D size, platform::Extent2D output);

// Where the jitter moves the image in frame `frameNumber`: point frameNumber % sampleCount + 1 of the
// Halton sequences in bases 2 and 3, centered on the pixel. In pixels, x right and y down, each in
// [-0.5, 0.5). The first is (0, -1/6).
[[nodiscard]] math::Vec2 jitterOffset(u32 frameNumber, u32 sampleCount = kJitterSampleCount);

// `projection` moved so that, in an image of `size` pixels, every point lands `offset` pixels further right
// and down.
[[nodiscard]] math::Mat4 jitterProjection(const math::Mat4& projection, math::Vec2 offset,
                                          platform::Extent2D size);

// The constants of the frame that every pass reads (shaders/common/frame.slang): the camera's view and
// projection with their inverses, its position and near plane, the size of the 3D image and the number of the
// frame. They are written once per frame into a buffer in Upload memory, and the passes receive its address
// in their push constants (the frameConstants argument of their addPass). Renderer owns one; a program that
// builds its frame from the passes, such as a test, creates its own. Created after the Device and destroyed
// before it.
class FrameConstantsBuffer
{
public:
    // Creates one buffer for each frame in flight; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<FrameConstantsBuffer> create(rhi::Device& device);
    // Destroys the buffers; the device lets them go once the GPU has finished with them.
    ~FrameConstantsBuffer();
    FrameConstantsBuffer(FrameConstantsBuffer&& other) noexcept;
    FrameConstantsBuffer& operator=(FrameConstantsBuffer&& other) noexcept;
    FrameConstantsBuffer(const FrameConstantsBuffer&) = delete;
    FrameConstantsBuffer& operator=(const FrameConstantsBuffer&) = delete;

    // Writes the constants of a frame and returns the address of the buffer that holds them
    // (Device::bufferAddress), for the passes of the frame. `sceneSize` is the size of the 3D image the frame
    // draws, the G-buffer's; `frameNumber` counts the frames; `jitter` moves the projection by that many
    // pixels (jitterOffset), or not at all. Call it once per frame, before executing the graph: the buffers
    // rotate over rhi::kFramesInFlight frames, and the one written now was last read by the frame that
    // finished kFramesInFlight frames ago. `textureSize` is the size of the textures that hold the image,
    // when they reserve more than it uses (TransientTextureDesc::reservedWidth). `mipBias` is added to the
    // mip level of the materials' textures.
    [[nodiscard]] u64 write(const RenderCamera& camera, platform::Extent2D sceneSize, u32 frameNumber,
                            math::Vec2 jitter = math::Vec2(0.0f), platform::Extent2D textureSize = {},
                            f32 mipBias = 0.0f);

private:
    FrameConstantsBuffer(rhi::Device& device,
                         const std::array<rhi::BufferHandle, rhi::kFramesInFlight>& buffers);
    void destroy();

    rhi::Device* m_device = nullptr;
    std::array<rhi::BufferHandle, rhi::kFramesInFlight> m_buffers{};
    u32 m_nextBuffer = 0;
};

} // namespace kay::render
