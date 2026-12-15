// SPDX-License-Identifier: MIT
// Private to render: a buffer that the CPU fills anew every frame with as much as the frame needs, such as
// the instances of the scene, the lines of the debug drawing or the vertices of ImGui.
#pragma once

#include <array>

#include "kay/core/Types.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// An Upload buffer for each frame in flight, used in turn. Each is created the first time it is needed, with
// `minSize` bytes at least, and replaced by a larger one when a frame does not fit. Created after the Device
// and destroyed before it.
class FrameUploadBuffer
{
public:
    // `desc` gives the name and the uses; its size is the smallest one of the buffers.
    FrameUploadBuffer(rhi::Device& device, rhi::BufferDesc desc);
    // Destroys the buffers; the device lets them go once the GPU has finished with them.
    ~FrameUploadBuffer();
    FrameUploadBuffer(FrameUploadBuffer&& other) noexcept;
    FrameUploadBuffer& operator=(FrameUploadBuffer&& other) noexcept;
    FrameUploadBuffer(const FrameUploadBuffer&) = delete;
    FrameUploadBuffer& operator=(const FrameUploadBuffer&) = delete;

    // The buffer of this frame, with room for `bytes`, its old contents no longer needed: the GPU read them
    // in the frame that finished rhi::kFramesInFlight frames ago. Call it once per frame at most. Invalid
    // (logged) when the buffer cannot be created.
    [[nodiscard]] rhi::BufferHandle take(u64 bytes);

private:
    struct Entry
    {
        rhi::BufferHandle buffer;
        u64 size = 0;
    };

    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::BufferDesc m_desc;
    std::array<Entry, rhi::kFramesInFlight> m_entries{};
    u32 m_next = 0;
};

} // namespace kay::render
