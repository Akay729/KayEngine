// SPDX-License-Identifier: MIT
#include "FrameUploadBuffer.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace kay::render
{

FrameUploadBuffer::FrameUploadBuffer(rhi::Device& device, rhi::BufferDesc desc)
    : m_device(&device), m_desc(std::move(desc))
{
    m_desc.memory = rhi::MemoryType::Upload;
}

FrameUploadBuffer::~FrameUploadBuffer()
{
    destroy();
}

FrameUploadBuffer::FrameUploadBuffer(FrameUploadBuffer&& other) noexcept
    : m_device(other.m_device), m_desc(std::move(other.m_desc)),
      m_entries(std::exchange(other.m_entries, {})), m_next(std::exchange(other.m_next, 0u))
{
}

FrameUploadBuffer& FrameUploadBuffer::operator=(FrameUploadBuffer&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_desc = std::move(other.m_desc);
        m_entries = std::exchange(other.m_entries, {});
        m_next = std::exchange(other.m_next, 0u);
    }
    return *this;
}

void FrameUploadBuffer::destroy()
{
    for (Entry& entry : m_entries)
    {
        if (entry.buffer)
        {
            m_device->destroyBuffer(entry.buffer);
            entry = Entry{};
        }
    }
}

rhi::BufferHandle FrameUploadBuffer::take(u64 bytes)
{
    Entry& entry = m_entries[m_next];
    m_next = (m_next + 1) % rhi::kFramesInFlight;
    if (entry.size < bytes)
    {
        m_device->destroyBuffer(entry.buffer); // an invalid handle is ignored
        entry = Entry{};
        rhi::BufferDesc desc = m_desc;
        desc.size = std::max(m_desc.size, std::bit_ceil(bytes));
        entry.buffer = m_device->createBuffer(desc); // logs when it fails
        entry.size = entry.buffer ? desc.size : 0;
    }
    return entry.buffer;
}

} // namespace kay::render
