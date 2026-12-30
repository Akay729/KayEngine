// SPDX-License-Identifier: MIT
// Tests for kay::LinearArena: alignment, blocks that fill up, reset, and the memory it reuses.

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/core/LinearArena.h"
#include "kay/core/Types.h"

namespace
{

using kay::LinearArena;
using kay::u32;
using kay::u8;
using kay::usize;

[[nodiscard]] bool isAligned(const void* address, usize alignment)
{
    return reinterpret_cast<std::uintptr_t>(address) % alignment == 0;
}

struct alignas(64) CacheLine
{
    std::array<u32, 16> values{};
};

} // namespace

TEST_CASE("LinearArena: every allocation has its alignment, and its own bytes")
{
    LinearArena arena(256);
    struct Allocation
    {
        u8* bytes;
        usize size;
        u8 value;
    };
    std::vector<Allocation> allocations;
    u8 value = 0;
    // Odd sizes, so that each alignment has something to correct. Beyond 16 it is more than new gives the
    // blocks, and 512 is more than a block.
    for (const usize alignment : {usize{1}, usize{2}, usize{8}, usize{16}, usize{64}, usize{512}, usize{4}})
    {
        for (const usize size : {usize{1}, usize{7}, usize{33}})
        {
            CAPTURE(alignment);
            CAPTURE(size);
            auto* const bytes = static_cast<u8*>(arena.allocate(size, alignment));
            REQUIRE(bytes != nullptr);
            CHECK(isAligned(bytes, alignment));
            std::memset(bytes, ++value, size);
            allocations.push_back({bytes, size, value});
        }
    }
    // Nothing was written over something else, not even across the blocks.
    for (const Allocation& allocation : allocations)
    {
        CAPTURE(int{allocation.value});
        for (usize i = 0; i < allocation.size; ++i)
        {
            CHECK(allocation.bytes[i] == allocation.value);
        }
    }

    CHECK(isAligned(arena.allocate(3), alignof(std::max_align_t)));
    const CacheLine* const line = arena.create<CacheLine>();
    CHECK(isAligned(line, 64));
    CHECK(line->values[15] == 0u);
    CHECK(arena.allocate(0) != nullptr);
}

TEST_CASE("LinearArena: a full block makes room for another, and an allocation can be larger than a block")
{
    LinearArena arena(128);
    CHECK(arena.capacityBytes() == 0u); // no memory before it is needed
    CHECK(arena.usedBytes() == 0u);

    auto* const first = static_cast<u8*>(arena.allocate(100, 1));
    std::memset(first, 0xAB, 100);
    CHECK(arena.capacityBytes() == 128u);
    CHECK(arena.usedBytes() == 100u);
    // Exactly what is left of the block.
    CHECK(arena.allocate(28, 1) == first + 100);
    CHECK(arena.capacityBytes() == 128u);
    CHECK(arena.usedBytes() == 128u);

    static_cast<void>(arena.allocate(1, 1));
    CHECK(arena.capacityBytes() == 256u);
    CHECK(arena.usedBytes() == 129u);
    // The first allocation has not moved.
    CHECK(first[0] == 0xAB);
    CHECK(first[99] == 0xAB);

    auto* const large = static_cast<u8*>(arena.allocate(1000, 1));
    std::memset(large, 0xCD, 1000);
    CHECK(arena.capacityBytes() >= 1256u);
    CHECK(first[99] == 0xAB);
}

TEST_CASE("LinearArena: after a reset the same allocations take the same memory, and none from the heap")
{
    LinearArena arena(128);
    const auto fill = [&arena](std::array<void*, 5>& addresses)
    {
        usize size = 40;
        for (void*& address : addresses)
        {
            address = arena.allocate(size, 8);
            size += 40; // the last ones are larger than a block
        }
    };
    std::array<void*, 5> first{};
    std::array<void*, 5> second{};
    fill(first);
    const usize used = arena.usedBytes();
    const usize capacity = arena.capacityBytes();

    kay::tests::AllocationCounter counter;
    arena.reset();
    const usize usedAfterReset = arena.usedBytes();
    fill(second);
    counter.stop();
    INFO(counter.report());
    CHECK(counter.count() == 0u);
    CHECK(usedAfterReset == 0u);
    CHECK(second == first);
    CHECK(arena.usedBytes() == used);
    CHECK(arena.capacityBytes() == capacity);
}

TEST_CASE("LinearArena: copies of texts, and moving the arena")
{
    LinearArena arena;
    std::string text = "AmbientOcclusionUpsample";
    const std::string_view copy = arena.copy(text);
    text.assign("something else");
    CHECK(copy == "AmbientOcclusionUpsample");
    CHECK(arena.copy({}).empty());

    // What the arena gave out goes with its blocks, and the one left empty starts over.
    LinearArena moved(std::move(arena));
    CHECK(copy == "AmbientOcclusionUpsample");
    CHECK(moved.usedBytes() == copy.size());
    CHECK(arena.usedBytes() == 0u);
    CHECK(arena.capacityBytes() == 0u);
    CHECK(arena.copy("again") == "again");
    arena = std::move(moved);
    CHECK(copy == "AmbientOcclusionUpsample");
    CHECK(arena.usedBytes() == copy.size());
}

TEST_CASE("AllocationCounter: counts the allocations of its thread, until it stops")
{
    kay::tests::AllocationCounter counter;
    const std::vector<u32> numbers(100);
    std::string text(100, 'x'); // allocated inside the C++ library, for the test
    counter.stop();
    const std::vector<u32> after(100);
    CHECK(counter.count() == 2u);
    CHECK(counter.foreignCount() == 0u);
    CHECK(counter.report().starts_with("2 allocations of the program in 2 places"));
    CHECK(numbers.size() + after.size() + text.size() == 300u);
}
