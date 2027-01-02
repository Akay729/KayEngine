// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::net
{

// Writes a message one value after the other, each with the bits it needs. What is written is read back in
// the same order by a BitReader, with the same calls.
//
//     BitWriter writer(bytes);
//     writer.boolean(player.isCrouched);
//     writer.bits(player.slot, 2);              // from 0 to 3
//     writer.ranged(player.health, 0, 100);     // 7 bits
//     writer.text(player.name);
//     transport.send(connection, delivery, lane, writer.finish());
class BitWriter
{
public:
    // Writes to `bytes`, which it empties first: who keeps the vector for the next message allocates nothing.
    explicit BitWriter(std::vector<std::byte>& bytes);

    void boolean(bool value) { bits(value ? 1u : 0u, 1); }
    // The lowest `count` bits of `value`, from 0 to 64. What is above them must be 0 (assert).
    void bits(u64 value, u32 count);
    // A whole number between `min` and `max`, included (assert), with only the bits that the range needs.
    void ranged(i64 value, i64 min, i64 max);
    // A number that is almost always small: 8 bits below 128, 8 more for every 7 bits it has.
    void number(u64 value);
    void real(f32 value);
    // An f32 between `min` and `max`, which comes back within half of (max - min) / (2^count - 1). What is
    // outside becomes the nearest end.
    void quantized(f32 value, f32 min, f32 max, u32 count);
    // At most kMaxTextBytes: the rest is cut, never in the middle of a letter of UTF-8.
    void text(std::string_view value);
    void blob(std::span<const std::byte> value);

    [[nodiscard]] usize bitCount() const { return m_bits; }
    // Takes back what was written after the first `count` bits.
    void rewind(usize count);
    // The message: whole bytes, with zeros after the last bit. Nothing more can be written.
    [[nodiscard]] std::span<const std::byte> finish();

    static constexpr usize kMaxTextBytes = 255;

private:
    std::vector<std::byte>* m_bytes;
    u64 m_pending = 0; // the bits that do not fill a byte yet
    u32 m_pendingCount = 0;
    usize m_bits = 0;
    bool m_finished = false;
};

// Reads what a BitWriter wrote. The message comes from the network, so it can be anything: a read past its
// end, or a value out of its range, makes the reader fail, and from then on it gives zeros. Check once, at
// the end, before using what was read.
//
//     BitReader reader(event.bytes);
//     const bool crouched = reader.boolean();
//     ...
//     if (!reader.isDone()) { return; } // not a message of this kind
class BitReader
{
public:
    explicit BitReader(std::span<const std::byte> bytes) : m_bytes(bytes) {}

    [[nodiscard]] bool boolean() { return bits(1) != 0; }
    [[nodiscard]] u64 bits(u32 count);
    [[nodiscard]] i64 ranged(i64 min, i64 max);
    [[nodiscard]] u64 number();
    // Fails for what is not a number, and for the infinite: nothing of the engine writes them.
    [[nodiscard]] f32 real();
    [[nodiscard]] f32 quantized(f32 min, f32 max, u32 count);
    [[nodiscard]] std::string text();
    // Within the message, which must live as long.
    [[nodiscard]] std::span<const std::byte> blob();

    [[nodiscard]] bool hasFailed() const { return m_failed; }
    void fail() { m_failed = true; }
    // True when everything was right and the message ends here: nothing is left but the zeros of its last
    // byte.
    [[nodiscard]] bool isDone() const;
    [[nodiscard]] usize remainingBits() const { return m_bytes.size() * 8 - m_position; }

private:
    std::span<const std::byte> m_bytes;
    usize m_position = 0; // in bits
    bool m_failed = false;
};

} // namespace kay::net
