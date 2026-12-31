// SPDX-License-Identifier: MIT
// Tests for the memory of the process and for the heap that containers hold.

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Config.h"
#include "kay/core/Handle.h"
#include "kay/core/Memory.h"
#include "kay/core/Types.h"

using kay::u32;
using kay::u64;
using kay::usize;

TEST_CASE("Memory: processMemoryBytes counts the memory the process has written")
{
    const std::optional<u64> before = kay::processMemoryBytes();
#if KAY_PLATFORM_LINUX
    REQUIRE(before.has_value());
    // A program with the tests, doctest and the libraries takes more than 1 MiB and less than 64 GiB: a wrong
    // unit falls outside.
    constexpr u64 kMebibyte = 1024 * 1024;
    CHECK(*before > kMebibyte);
    CHECK(*before < 65536 * kMebibyte);

    // Memory taken and written, which the system must give. The margin is for what else the process frees
    // meanwhile.
    constexpr usize kBytes = 64 * kMebibyte;
    const std::vector<std::byte> block(kBytes, std::byte{1});
    const std::optional<u64> after = kay::processMemoryBytes();
    REQUIRE(after.has_value());
    CHECK(*after > *before + kBytes - 8 * kMebibyte);
    CHECK(block.back() == std::byte{1});
#else
    CHECK_FALSE(before.has_value());
#endif
}

TEST_CASE("Memory: shrinkToFit gives back what a vector does not use")
{
    std::vector<std::unique_ptr<u32>> numbers;
    numbers.reserve(100);
    numbers.push_back(std::make_unique<u32>(7));
    numbers.push_back(std::make_unique<u32>(8));
    kay::shrinkToFit(numbers);
    CHECK(numbers.capacity() == 2);
    REQUIRE(numbers.size() == 2);
    CHECK(*numbers[1] == 8);
    const auto* const data = numbers.data();
    kay::shrinkToFit(numbers);
    CHECK(numbers.data() == data); // there was nothing to give back
}

TEST_CASE("Memory: heapBytes counts what a container has reserved")
{
    std::vector<u32> numbers;
    CHECK(kay::heapBytes(numbers) == 0u);
    numbers.reserve(100);
    CHECK(kay::heapBytes(numbers) == numbers.capacity() * 4);
    CHECK(kay::heapBytes(numbers) >= 400u);

    CHECK(kay::heapBytes(std::string()) == 0u);
    CHECK(kay::heapBytes(std::string("short")) == 0u);
    const std::string text(1000, 'x');
    CHECK(kay::heapBytes(text) == text.capacity() + 1);

    struct Tag;
    kay::HandlePool<u64, Tag> pool;
    CHECK(pool.heapBytes() == 0u);
    pool.reserve(10);
    const u64 reserved = pool.heapBytes();
    CHECK(reserved >= 10 * sizeof(u64));
    // Within what is reserved, objects take nothing more.
    static_cast<void>(pool.emplace(u64{1}));
    CHECK(pool.heapBytes() == reserved);
}
