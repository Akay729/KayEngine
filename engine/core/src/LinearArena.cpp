// SPDX-License-Identifier: MIT
#include "kay/core/LinearArena.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>

#include "kay/core/Assert.h"

namespace kay
{

LinearArena::LinearArena(usize blockBytes) : m_blockBytes(blockBytes)
{
    KAY_ASSERT(blockBytes > 0);
}

LinearArena::LinearArena(LinearArena&& other) noexcept
    : m_blocks(std::exchange(other.m_blocks, {})), m_blockBytes(other.m_blockBytes),
      m_current(std::exchange(other.m_current, 0)), m_offset(std::exchange(other.m_offset, 0))
{
}

LinearArena& LinearArena::operator=(LinearArena&& other) noexcept
{
    if (this != &other)
    {
        m_blocks = std::exchange(other.m_blocks, {});
        m_blockBytes = other.m_blockBytes;
        m_current = std::exchange(other.m_current, 0);
        m_offset = std::exchange(other.m_offset, 0);
    }
    return *this;
}

void* LinearArena::allocate(usize bytes, usize alignment)
{
    KAY_ASSERT_MSG(std::has_single_bit(alignment), "LinearArena: alignment {} is not a power of two",
                   alignment);
    for (; m_current < m_blocks.size(); ++m_current, m_offset = 0)
    {
        const Block& block = m_blocks[m_current];
        // The address is what must be aligned, not the offset: the blocks have only the alignment of new.
        const auto start = reinterpret_cast<std::uintptr_t>(block.memory.get());
        const usize offset = ((start + m_offset + alignment - 1) & ~(alignment - 1)) - start;
        if (offset <= block.bytes && bytes <= block.bytes - offset)
        {
            m_offset = offset + bytes;
            return block.memory.get() + offset;
        }
    }
    // No block left with enough room: a new one, where the allocation fits wherever it starts.
    Block& block = m_blocks.emplace_back();
    block.bytes = std::max(m_blockBytes, bytes + alignment);
    block.memory = std::make_unique_for_overwrite<std::byte[]>(block.bytes);
    return allocate(bytes, alignment);
}

std::string_view LinearArena::copy(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    auto* const characters = static_cast<char*>(allocate(text.size(), 1));
    std::memcpy(characters, text.data(), text.size());
    return {characters, text.size()};
}

void LinearArena::reset()
{
    m_current = 0;
    m_offset = 0;
}

usize LinearArena::usedBytes() const
{
    usize bytes = m_offset;
    for (usize i = 0; i < m_current; ++i)
    {
        bytes += m_blocks[i].bytes;
    }
    return bytes;
}

usize LinearArena::capacityBytes() const
{
    usize bytes = 0;
    for (const Block& block : m_blocks)
    {
        bytes += block.bytes;
    }
    return bytes;
}

} // namespace kay
