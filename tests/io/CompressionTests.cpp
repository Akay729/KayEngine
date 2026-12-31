// SPDX-License-Identifier: MIT
#include <cstddef>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/io/Compression.h"

using kay::i32;
using kay::u32;
using kay::usize;

namespace
{

// Bytes with something to compress: runs, and a few random values.
[[nodiscard]] std::vector<std::byte> someBytes(usize size)
{
    std::minstd_rand random(5);
    std::vector<std::byte> bytes(size);
    for (usize i = 0; i < size; ++i)
    {
        bytes[i] = static_cast<std::byte>(i % 7 == 0 ? (random() >> 8) & 0xFu : i / 512 & 0xFFu);
    }
    return bytes;
}

} // namespace

TEST_CASE("io::compress: what is compressed comes back the same at every level")
{
    for (const usize size : {usize{0}, usize{1}, usize{100}, usize{300'000}})
    {
        for (const i32 level : {1, kay::io::kFastCompressionLevel, kay::io::kDefaultCompressionLevel,
                                kay::io::kMaxCompressionLevel})
        {
            CAPTURE(size);
            CAPTURE(level);
            const std::vector<std::byte> bytes = someBytes(size);
            const std::optional<std::vector<std::byte>> compressed = kay::io::compress(bytes, level);
            REQUIRE(compressed.has_value());
            if (size > 1000)
            {
                CHECK(compressed->size() < size / 2);
            }
            std::vector<std::byte> back(size);
            CHECK(kay::io::decompress(*compressed, back));
            CHECK(back == bytes);
        }
    }
}

TEST_CASE("io::decompress: refuses blocks that are damaged, cut short or of another size")
{
    const std::vector<std::byte> bytes = someBytes(50'000);
    const std::optional<std::vector<std::byte>> compressed = kay::io::compress(bytes);
    REQUIRE(compressed.has_value());
    const std::span<const std::byte> all(*compressed);

    std::vector<std::byte> smaller(bytes.size() - 1);
    CHECK_FALSE(kay::io::decompress(all, smaller));
    std::vector<std::byte> larger(bytes.size() + 1);
    CHECK_FALSE(kay::io::decompress(all, larger));
    std::vector<std::byte> back(bytes.size());
    CHECK_FALSE(kay::io::decompress(all.first(all.size() / 2), back));
    CHECK_FALSE(kay::io::decompress({}, back));
    CHECK_FALSE(kay::io::decompress(std::span<const std::byte>(bytes).first(1000), back)); // not a zstd frame
    std::vector<std::byte> damaged = *compressed;
    damaged[0] ^= std::byte{0xFF}; // the number that every frame starts with
    CHECK_FALSE(kay::io::decompress(damaged, back));
}
