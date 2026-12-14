// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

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
    // draws, the G-buffer's; `frameNumber` counts the frames. Call it once per frame, before executing the
    // graph: the buffers rotate over rhi::kFramesInFlight frames, and the one written now was last read by
    // the frame that finished kFramesInFlight frames ago.
    [[nodiscard]] u64 write(const RenderCamera& camera, platform::Extent2D sceneSize, u32 frameNumber);

private:
    FrameConstantsBuffer(rhi::Device& device,
                         const std::array<rhi::BufferHandle, rhi::kFramesInFlight>& buffers);
    void destroy();

    rhi::Device* m_device = nullptr;
    std::array<rhi::BufferHandle, rhi::kFramesInFlight> m_buffers{};
    u32 m_nextBuffer = 0;
};

} // namespace kay::render
