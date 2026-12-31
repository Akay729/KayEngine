// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/Types.h"

namespace kay
{

/// 128 bits that stand for some content: two contents with the same hash are, in practice, the same content.
/// It tells changes and accidents, not attacks: XXH3 is fast, not a cryptographic hash.
struct Hash128
{
    u64 high = 0;
    u64 low = 0;

    [[nodiscard]] auto operator<=>(const Hash128& other) const = default;
};

/// 32 hexadecimal digits, lower case, `high` first.
[[nodiscard]] std::string toString(const Hash128& hash);
/// Reads what toString writes, upper case too; nullopt for anything else.
[[nodiscard]] std::optional<Hash128> hash128FromText(std::string_view text);

/// XXH3 of `bytes`, the same on every system and in every version of the engine: files keep it.
[[nodiscard]] u64 hash64(std::span<const std::byte> bytes);
[[nodiscard]] Hash128 hash128(std::span<const std::byte> bytes);

/// The hash of several pieces, one after the other:
///
///     Hasher hasher;
///     hasher.add("mesh"); // a text, with its length: "ab" and "c" are not "a" and "bc"
///     hasher.add(u32{3});
///     hasher.addBytes(file);
///     const Hash128 key = hasher.finish();
class Hasher
{
public:
    Hasher();
    ~Hasher();
    Hasher(Hasher&& other) noexcept;
    Hasher& operator=(Hasher&& other) noexcept;
    Hasher(const Hasher&) = delete;
    Hasher& operator=(const Hasher&) = delete;

    /// The bytes with their number.
    void addBytes(std::span<const std::byte> bytes);
    void add(std::string_view text);
    void add(const char* text) { add(std::string_view(text)); }
    void add(u32 value);
    void add(u64 value);
    void add(f32 value);
    void add(const Hash128& value);

    /// The hash of what was added so far; more can be added after.
    [[nodiscard]] Hash128 finish() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace kay
