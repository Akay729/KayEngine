// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/net/BitStream.h"

using namespace kay;
using kay::net::BitReader;
using kay::net::BitWriter;

TEST_CASE("net::BitStream: what is written is read back")
{
    std::vector<std::byte> bytes;
    BitWriter writer(bytes);
    writer.boolean(true);
    writer.bits(5, 3);
    writer.bits(0, 0);
    writer.ranged(-7, -10, 10);
    writer.ranged(3, 3, 3);
    writer.ranged(std::numeric_limits<i64>::min(), std::numeric_limits<i64>::min(),
                  std::numeric_limits<i64>::max());
    writer.bits(~u64{0}, 64);
    writer.number(0);
    writer.number(127);
    writer.number(128);
    writer.number(~u64{0});
    writer.real(-1.5f);
    writer.text("porta");
    const std::array<std::byte, 3> blob = {std::byte{1}, std::byte{2}, std::byte{255}};
    writer.blob(blob);
    writer.blob({});
    writer.boolean(true);
    const std::span<const std::byte> message = writer.finish();
    CHECK(message.size() == (writer.bitCount() + 7) / 8);

    BitReader reader(message);
    CHECK(reader.boolean());
    CHECK(reader.bits(3) == 5);
    CHECK(reader.bits(0) == 0);
    CHECK(reader.ranged(-10, 10) == -7);
    CHECK(reader.ranged(3, 3) == 3);
    CHECK(reader.ranged(std::numeric_limits<i64>::min(), std::numeric_limits<i64>::max()) ==
          std::numeric_limits<i64>::min());
    CHECK(reader.bits(64) == ~u64{0});
    CHECK(reader.number() == 0);
    CHECK(reader.number() == 127);
    CHECK(reader.number() == 128);
    CHECK(reader.number() == ~u64{0});
    CHECK(reader.real() == -1.5f);
    CHECK((reader.text() == "porta"));
    CHECK(std::ranges::equal(reader.blob(), blob));
    CHECK(reader.blob().empty());
    CHECK_FALSE(reader.isDone());
    CHECK(reader.boolean());
    CHECK(reader.isDone());
    CHECK_FALSE(reader.hasFailed());
}

TEST_CASE("net::BitStream: a value takes only the bits it needs")
{
    std::vector<std::byte> bytes;
    const auto bitsOf = [&bytes](auto&& write)
    {
        BitWriter writer(bytes);
        write(writer);
        return writer.bitCount();
    };
    CHECK(bitsOf([](BitWriter& w) { w.boolean(false); }) == 1);
    CHECK(bitsOf([](BitWriter& w) { w.ranged(100, 0, 100); }) == 7);
    CHECK(bitsOf([](BitWriter& w) { w.ranged(9, 9, 9); }) == 0);
    CHECK(bitsOf([](BitWriter& w) { w.number(100); }) == 8);
    CHECK(bitsOf([](BitWriter& w) { w.number(16383); }) == 16);
    CHECK(bitsOf([](BitWriter& w) { w.text("abc"); }) == 32);
}

TEST_CASE("net::BitStream: a quantized number comes back within half a step, and inside its ends")
{
    std::vector<std::byte> bytes;
    std::mt19937 random(3);
    std::uniform_real_distribution<f32> numbers(-12.0f, 12.0f);
    for (const u32 count : {1u, 8u, 12u, 20u, 32u})
    {
        CAPTURE(count);
        const f64 step = 20.0 / (std::pow(2.0, static_cast<f64>(count)) - 1.0);
        f64 largest = 0.0;
        for (int i = 0; i < 500; ++i)
        {
            const f32 value = numbers(random);
            BitWriter writer(bytes);
            writer.quantized(value, -10.0f, 10.0f, count);
            BitReader reader(writer.finish());
            const f32 read = reader.quantized(-10.0f, 10.0f, count);
            CHECK(read >= -10.0f);
            CHECK(read <= 10.0f);
            largest = std::max(largest, std::abs(static_cast<f64>(read) -
                                                 static_cast<f64>(std::clamp(value, -10.0f, 10.0f))));
        }
        // An f32 near 10 is a millionth apart from the next.
        CHECK(largest <= step * 0.5 + 1e-6);
    }
    BitWriter writer(bytes);
    writer.quantized(std::numeric_limits<f32>::quiet_NaN(), -10.0f, 10.0f, 8);
    writer.quantized(-10.0f, -10.0f, 10.0f, 8);
    writer.quantized(10.0f, -10.0f, 10.0f, 8);
    BitReader reader(writer.finish());
    CHECK(reader.quantized(-10.0f, 10.0f, 8) == -10.0f);
    CHECK(reader.quantized(-10.0f, 10.0f, 8) == -10.0f);
    CHECK(reader.quantized(-10.0f, 10.0f, 8) == 10.0f);
}

TEST_CASE("net::BitStream: a text too long is cut between two letters")
{
    std::vector<std::byte> bytes;
    const auto readBack = [&bytes](std::string_view text)
    {
        BitWriter writer(bytes);
        writer.text(text);
        BitReader reader(writer.finish());
        const std::string read = reader.text();
        CHECK(reader.isDone());
        return read;
    };
    CHECK((readBack("") == ""));
    CHECK((readBack(std::string(255, 'a')) == std::string(255, 'a')));
    CHECK((readBack(std::string(300, 'a')) == std::string(255, 'a')));
    // The letter has two bytes, and the second would be the 256th.
    CHECK((readBack(std::string(254, 'a') + "\xc3\xa8") == std::string(254, 'a')));
    CHECK((readBack(std::string(253, 'a') + "\xc3\xa8") == std::string(253, 'a') + "\xc3\xa8"));
}

TEST_CASE("net::BitStream: what is not a message of ours makes the reader fail, and nothing else")
{
    const std::array<std::byte, 1> one = {std::byte{0xff}};
    {
        BitReader reader(one);
        CHECK(reader.bits(9) == 0);
        CHECK(reader.hasFailed());
        CHECK(reader.bits(1) == 0); // from then on, zeros
        CHECK_FALSE(reader.isDone());
    }
    {
        BitReader reader(one);
        CHECK(reader.ranged(0, 100) == 0); // 127
        CHECK(reader.hasFailed());
    }
    {
        BitReader reader(one);
        CHECK(reader.text().empty()); // 255 letters that are not there
        CHECK(reader.hasFailed());
    }
    {
        BitReader reader(one);
        CHECK(reader.bits(4) == 15);
        CHECK_FALSE(reader.isDone()); // ones after the end
    }
    {
        const std::array<std::byte, 4> infinite = {std::byte{0}, std::byte{0}, std::byte{0x80},
                                                   std::byte{0x7f}};
        BitReader reader(infinite);
        CHECK(reader.real() == 0.0f);
        CHECK(reader.hasFailed());
    }
    {
        std::array<std::byte, 11> endless;
        endless.fill(std::byte{0xff});
        BitReader reader(endless);
        CHECK(reader.number() == 0);
        CHECK(reader.hasFailed());
    }
    // Any bytes, read in any way: it ends, and says so.
    std::mt19937 random(11);
    for (int i = 0; i < 20000; ++i)
    {
        std::array<std::byte, 24> bytes;
        std::ranges::generate(bytes, [&random] { return static_cast<std::byte>(random()); });
        const std::span<const std::byte> all(bytes);
        BitReader reader(all.first(random() % all.size()));
        for (int call = 0; call < 12; ++call)
        {
            switch (random() % 7)
            {
                case 0:
                    static_cast<void>(reader.boolean());
                    break;
                case 1:
                    static_cast<void>(reader.bits(static_cast<u32>(random() % 65)));
                    break;
                case 2:
                    CHECK(reader.ranged(-3, 90) <= 90);
                    break;
                case 3:
                    static_cast<void>(reader.number());
                    break;
                case 4:
                    CHECK(std::isfinite(reader.real()));
                    break;
                case 5:
                    static_cast<void>(reader.text());
                    break;
                default:
                    CHECK(reader.blob().size() <= bytes.size());
                    break;
            }
        }
        CHECK(reader.remainingBits() <= bytes.size() * 8);
    }
}
