// SPDX-License-Identifier: MIT
#include "kay/net/BitStream.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "kay/core/Assert.h"

namespace kay::net
{
namespace
{

constexpr u64 lowest(u32 count)
{
    return count >= 64 ? ~u64{0} : (u64{1} << count) - 1;
}

// Without signs, so that the widest range does not overflow.
constexpr u64 distance(i64 from, i64 to)
{
    return static_cast<u64>(to) - static_cast<u64>(from);
}

// The bytes of `text` that fit in `size` without cutting a letter in two.
usize wholeLetters(std::string_view text, usize size)
{
    if (text.size() <= size)
    {
        return text.size();
    }
    // The bytes of a letter after its first one are 10xxxxxx.
    while (size > 0 && (static_cast<u8>(text[size]) & 0xc0u) == 0x80u)
    {
        --size;
    }
    return size;
}

} // namespace

BitWriter::BitWriter(std::vector<std::byte>& bytes) : m_bytes(&bytes)
{
    bytes.clear();
}

void BitWriter::bits(u64 value, u32 count)
{
    KAY_ASSERT_MSG(!m_finished, "The message is finished");
    KAY_ASSERT_MSG(count <= 64 && (value & ~lowest(count)) == 0, "{} does not fit in {} bits", value, count);
    m_bits += count;
    while (count > 0)
    {
        const u32 taken = std::min(count, 8 - m_pendingCount);
        m_pending |= (value & lowest(taken)) << m_pendingCount;
        m_pendingCount += taken;
        value = taken < 64 ? value >> taken : 0;
        count -= taken;
        if (m_pendingCount == 8)
        {
            m_bytes->push_back(static_cast<std::byte>(m_pending));
            m_pending = 0;
            m_pendingCount = 0;
        }
    }
}

void BitWriter::ranged(i64 value, i64 min, i64 max)
{
    KAY_ASSERT_MSG(min <= value && value <= max, "{} is not between {} and {}", value, min, max);
    bits(distance(min, value), static_cast<u32>(std::bit_width(distance(min, max))));
}

void BitWriter::number(u64 value)
{
    while (value >= 0x80)
    {
        bits((value & 0x7f) | 0x80, 8);
        value >>= 7;
    }
    bits(value, 8);
}

void BitWriter::real(f32 value)
{
    bits(std::bit_cast<u32>(value), 32);
}

void BitWriter::quantized(f32 value, f32 min, f32 max, u32 count)
{
    KAY_ASSERT_MSG(min < max && count >= 1 && count <= 32, "{} bits between {} and {}", count, min, max);
    const f64 steps = static_cast<f64>(lowest(count));
    const f64 where =
        (static_cast<f64>(value) - static_cast<f64>(min)) / (static_cast<f64>(max) - static_cast<f64>(min));
    // Not a number becomes the lowest: the comparison is false.
    const f64 inside = where > 0.0 ? std::min(where, 1.0) : 0.0;
    bits(static_cast<u64>(std::llround(inside * steps)), count);
}

void BitWriter::text(std::string_view value)
{
    const std::string_view kept = value.substr(0, wholeLetters(value, kMaxTextBytes));
    bits(kept.size(), 8);
    for (const char letter : kept)
    {
        bits(static_cast<u8>(letter), 8);
    }
}

void BitWriter::blob(std::span<const std::byte> value)
{
    number(value.size());
    // From a whole byte on, so that the reader gives it without a copy.
    bits(0, (8 - m_pendingCount) % 8);
    KAY_ASSERT(m_pendingCount == 0);
    m_bytes->insert(m_bytes->end(), value.begin(), value.end());
    m_bits += value.size() * 8;
}

void BitWriter::rewind(usize count)
{
    KAY_ASSERT_MSG(!m_finished && count <= m_bits, "{} bits of {}", count, m_bits);
    const usize whole = count / 8;
    if (whole < m_bytes->size())
    {
        m_pending = static_cast<u64>((*m_bytes)[whole]);
        m_bytes->resize(whole);
    }
    m_pendingCount = static_cast<u32>(count % 8);
    m_pending &= lowest(m_pendingCount);
    m_bits = count;
}

std::span<const std::byte> BitWriter::finish()
{
    if (!m_finished && m_pendingCount > 0)
    {
        m_bytes->push_back(static_cast<std::byte>(m_pending));
    }
    m_finished = true;
    return *m_bytes;
}

u64 BitReader::bits(u32 count)
{
    KAY_ASSERT_MSG(count <= 64, "{} bits", count);
    if (m_failed || remainingBits() < count)
    {
        m_failed = true;
        return 0;
    }
    u64 value = 0;
    for (u32 read = 0; read < count;)
    {
        const u32 offset = static_cast<u32>(m_position % 8);
        const u32 taken = std::min(count - read, 8 - offset);
        const u64 byte = static_cast<u64>(m_bytes[m_position / 8]) >> offset;
        value |= (byte & lowest(taken)) << read;
        read += taken;
        m_position += taken;
    }
    return value;
}

i64 BitReader::ranged(i64 min, i64 max)
{
    KAY_ASSERT(min <= max);
    const u64 range = distance(min, max);
    const u64 value = bits(static_cast<u32>(std::bit_width(range)));
    if (value > range)
    {
        m_failed = true;
    }
    return m_failed ? min : static_cast<i64>(static_cast<u64>(min) + value);
}

u64 BitReader::number()
{
    u64 value = 0;
    for (u32 shift = 0; shift < 64; shift += 7)
    {
        const u64 byte = bits(8);
        const u64 part = byte & 0x7f;
        // The last byte has room for one bit.
        if (shift == 63 && byte > 1)
        {
            break;
        }
        value |= part << shift;
        if ((byte & 0x80) == 0)
        {
            return m_failed ? 0 : value;
        }
    }
    m_failed = true;
    return 0;
}

f32 BitReader::real()
{
    const f32 value = std::bit_cast<f32>(static_cast<u32>(bits(32)));
    if (!std::isfinite(value))
    {
        m_failed = true;
        return 0.0f;
    }
    return value;
}

f32 BitReader::quantized(f32 min, f32 max, u32 count)
{
    KAY_ASSERT(min < max && count >= 1 && count <= 32);
    const f64 where = static_cast<f64>(bits(count)) / static_cast<f64>(lowest(count));
    const f64 value = static_cast<f64>(min) + where * (static_cast<f64>(max) - static_cast<f64>(min));
    return std::clamp(static_cast<f32>(value), min, max);
}

std::string BitReader::text()
{
    const usize size = static_cast<usize>(bits(8));
    if (m_failed || remainingBits() < size * 8)
    {
        m_failed = true;
        return {};
    }
    std::string value(size, '\0');
    for (char& letter : value)
    {
        letter = static_cast<char>(bits(8));
    }
    return value;
}

std::span<const std::byte> BitReader::blob()
{
    const u64 size = number();
    if (bits(static_cast<u32>((8 - m_position % 8) % 8)) != 0)
    {
        m_failed = true;
    }
    if (m_failed || remainingBits() / 8 < size)
    {
        m_failed = true;
        return {};
    }
    const std::span<const std::byte> value = m_bytes.subspan(m_position / 8, static_cast<usize>(size));
    m_position += value.size() * 8;
    return value;
}

bool BitReader::isDone() const
{
    if (m_failed || remainingBits() >= 8)
    {
        return false;
    }
    const u32 offset = static_cast<u32>(m_position % 8);
    return offset == 0 || (static_cast<u32>(m_bytes[m_position / 8]) >> offset) == 0;
}

} // namespace kay::net
