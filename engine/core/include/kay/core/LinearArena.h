// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <memory>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Types.h"

namespace kay
{
/// Memory for data that all goes away together, such as what a frame builds: an allocation only moves a mark
/// forward, nothing is freed on its own, and reset() takes everything back at once.
///
/// The memory comes in blocks, which the arena keeps until it is destroyed: when one is full the arena moves
/// on to the next, or adds it, and what it gave out before stays where it is. So a loop that asks for the
/// same amounts after each reset() reaches the heap only the first time. For one thread at a time: whoever
/// needs memory on several threads keeps an arena for each.
class LinearArena
{
public:
    static constexpr usize kDefaultBlockBytes = usize{16} * 1024;

    /// Takes no memory until the first allocation. A block has `blockBytes` bytes, or more when a single
    /// allocation needs them.
    explicit LinearArena(usize blockBytes = kDefaultBlockBytes);
    /// The other arena is left empty and can be used again. The memory it gave out stays valid, and is now of
    /// this one.
    LinearArena(LinearArena&& other) noexcept;
    LinearArena& operator=(LinearArena&& other) noexcept;
    LinearArena(const LinearArena&) = delete;
    LinearArena& operator=(const LinearArena&) = delete;
    ~LinearArena() = default;

    /// `bytes` bytes, not initialized, at a multiple of `alignment`, a power of two. They are valid until the
    /// next reset(). Never nullptr, not even for 0 bytes.
    [[nodiscard]] void* allocate(usize bytes, usize alignment = alignof(std::max_align_t));

    /// A T built from `args`. reset() runs no destructors, so T must not need one: a type that does usually
    /// owns memory of the heap, which is what the arena is there to avoid.
    template <typename T, typename... Args>
    [[nodiscard]] T* create(Args&&... args)
    {
        static_assert(std::is_trivially_destructible_v<T>, "LinearArena never runs the destructor of a T");
        return ::new (allocate(sizeof(T), alignof(T))) T(std::forward<Args>(args)...);
    }

    /// A copy of `text`.
    [[nodiscard]] std::string_view copy(std::string_view text);

    /// Takes back everything allocated so far, and keeps the blocks for what comes next.
    void reset();

    /// The bytes allocated since the last reset(), with those lost to alignment and at the end of the blocks.
    [[nodiscard]] usize usedBytes() const;
    /// The bytes of all the blocks.
    [[nodiscard]] usize capacityBytes() const;

private:
    struct Block
    {
        std::unique_ptr<std::byte[]> memory;
        usize bytes = 0;
    };

    std::vector<Block> m_blocks;
    usize m_blockBytes;
    usize m_current = 0; // the block in use, into m_blocks
    usize m_offset = 0;  // the first free byte of that block
};
} // namespace kay
