// SPDX-License-Identifier: MIT
#include "kay/render/TexturePool.h"

#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Assert.h"

namespace kay::render
{

TexturePool::~TexturePool()
{
    KAY_ASSERT_MSG(!m_executing, "TexturePool destroyed during an execution");
    for (const Entry& entry : m_entries)
    {
        m_device->destroyTexture(entry.texture); // waits for the frames that may still use it
    }
}

void TexturePool::beginExecution()
{
    KAY_ASSERT_MSG(!m_executing, "TexturePool: an execution began before the previous one ended");
    m_executing = true;
    ++m_execution;
}

rhi::TextureHandle TexturePool::acquire(u32 width, u32 height, rhi::Format format, u32 samples,
                                        rhi::TextureUsage usage, std::string_view name)
{
    KAY_ASSERT(m_executing);
    Entry* found = nullptr;
    for (Entry& entry : m_entries)
    {
        if (entry.inUse || entry.width != width || entry.height != height || entry.format != format ||
            entry.samples != samples || entry.usage != usage)
        {
            continue;
        }
        if (entry.name == name)
        {
            found = &entry;
            break;
        }
        if (found == nullptr)
        {
            found = &entry;
        }
    }

    if (found == nullptr)
    {
        rhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = format;
        desc.samples = samples;
        desc.usage = usage;
        desc.debugName = name;
        const rhi::TextureHandle texture = m_device->createTexture(desc);
        if (!texture.isValid())
        {
            return {}; // createTexture has logged why
        }
        found = &m_entries.emplace_back();
        found->texture = texture;
        found->width = width;
        found->height = height;
        found->format = format;
        found->samples = samples;
        found->usage = usage;
        found->name = name;
    }
    found->inUse = true;
    found->lastExecution = m_execution;
    return found->texture;
}

void TexturePool::endExecution()
{
    KAY_ASSERT(m_executing);
    m_executing = false;
    for (Entry& entry : m_entries)
    {
        entry.inUse = false;
    }
    std::erase_if(m_entries,
                  [this](const Entry& entry)
                  {
                      if (m_execution - entry.lastExecution < kMaxIdleExecutions)
                      {
                          return false;
                      }
                      m_device->destroyTexture(entry.texture);
                      return true;
                  });
}

u64 TexturePool::pixelBytes() const
{
    u64 bytes = 0;
    for (const Entry& entry : m_entries)
    {
        bytes += u64{entry.width} * entry.height * rhi::formatBytesPerPixel(entry.format) * entry.samples;
    }
    return bytes;
}

} // namespace kay::render
