// SPDX-License-Identifier: MIT
#include "kay/render/FrameConstantsBuffer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/math/Math.h"

namespace kay::render
{

std::optional<FrameConstantsBuffer> FrameConstantsBuffer::create(rhi::Device& device)
{
    std::array<rhi::BufferHandle, rhi::kFramesInFlight> buffers{};
    for (rhi::BufferHandle& buffer : buffers)
    {
        rhi::BufferDesc desc;
        desc.size = sizeof(FrameConstants);
        desc.memory = rhi::MemoryType::Upload;
        desc.debugName = "Frame constants";
        buffer = device.createBuffer(desc);
        if (!buffer)
        {
            for (const rhi::BufferHandle created : buffers)
            {
                device.destroyBuffer(created); // invalid handles are ignored
            }
            return std::nullopt; // createBuffer has logged why
        }
    }
    return FrameConstantsBuffer(device, buffers);
}

FrameConstantsBuffer::FrameConstantsBuffer(rhi::Device& device,
                                           const std::array<rhi::BufferHandle, rhi::kFramesInFlight>& buffers)
    : m_device(&device), m_buffers(buffers)
{
}

FrameConstantsBuffer::~FrameConstantsBuffer()
{
    destroy();
}

FrameConstantsBuffer::FrameConstantsBuffer(FrameConstantsBuffer&& other) noexcept
    : m_device(other.m_device), m_buffers(std::exchange(other.m_buffers, {})),
      m_nextBuffer(std::exchange(other.m_nextBuffer, 0u))
{
}

FrameConstantsBuffer& FrameConstantsBuffer::operator=(FrameConstantsBuffer&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_buffers = std::exchange(other.m_buffers, {});
        m_nextBuffer = std::exchange(other.m_nextBuffer, 0u);
    }
    return *this;
}

void FrameConstantsBuffer::destroy()
{
    for (rhi::BufferHandle& buffer : m_buffers)
    {
        if (buffer)
        {
            m_device->destroyBuffer(buffer);
            buffer = {};
        }
    }
}

math::Vec2 jitterOffset(u32 frameNumber)
{
    const u32 index = frameNumber % kJitterSampleCount + 1;
    return {math::halton(index, 2) - 0.5f, math::halton(index, 3) - 0.5f};
}

math::Mat4 jitterProjection(const math::Mat4& projection, math::Vec2 offset, platform::Extent2D size)
{
    // A move in normalized device coordinates, applied after the projection: x' = x + dx w, so x' / w moves
    // by dx whatever the depth. Rows of pixels go down, +Y in normalized device coordinates goes up.
    math::Mat4 move(1.0f);
    move[3][0] = 2.0f * offset.x / static_cast<f32>(std::max(size.width, 1u));
    move[3][1] = -2.0f * offset.y / static_cast<f32>(std::max(size.height, 1u));
    return move * projection;
}

u64 FrameConstantsBuffer::write(const RenderCamera& camera, platform::Extent2D sceneSize, u32 frameNumber,
                                math::Vec2 jitter)
{
    const rhi::BufferHandle buffer = m_buffers[m_nextBuffer];
    KAY_ASSERT_MSG(buffer, "FrameConstantsBuffer::write on a moved-from buffer");
    m_nextBuffer = (m_nextBuffer + 1) % rhi::kFramesInFlight;

    const math::Mat4 projection = jitter == math::Vec2(0.0f)
                                      ? camera.projection
                                      : jitterProjection(camera.projection, jitter, sceneSize);
    FrameConstants constants;
    constants.viewFromWorld = camera.view;
    constants.clipFromView = projection;
    constants.clipFromWorld = projection * camera.view;
    constants.worldFromView = glm::inverse(camera.view);
    constants.viewFromClip = glm::inverse(projection);
    // The inverse of clipFromWorld, from the two inverses above: one inversion fewer.
    constants.worldFromClip = constants.worldFromView * constants.viewFromClip;
    constants.cameraPosition = camera.position;
    constants.nearPlane = camera.nearPlane;
    constants.sceneSize = {sceneSize.width, sceneSize.height};
    constants.frameNumber = frameNumber;
    constants.unjitteredClipFromWorld = camera.projection * camera.view;
    constants.previousClipFromWorld =
        camera.previousClipFromWorld.value_or(constants.unjitteredClipFromWorld);
    constants.jitter = jitter;
    const std::span<std::byte> memory = m_device->mappedMemory(buffer);
    KAY_ASSERT(memory.size() >= sizeof(FrameConstants));
    std::memcpy(memory.data(), &constants, sizeof(FrameConstants));
    return m_device->bufferAddress(buffer);
}

} // namespace kay::render
