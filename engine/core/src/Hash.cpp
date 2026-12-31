// SPDX-License-Identifier: MIT
#include "kay/core/Hash.h"

#include <bit>
#include <format>

#include <xxhash.h>

#include "kay/core/Assert.h"

namespace kay
{

struct Hasher::State
{
    struct Deleter
    {
        void operator()(XXH3_state_t* state) const { XXH3_freeState(state); }
    };
    // Allocated by xxHash, which wants it aligned to 64 bytes.
    std::unique_ptr<XXH3_state_t, Deleter> xxh{XXH3_createState()};
};

namespace
{

[[nodiscard]] Hash128 fromXxh(XXH128_hash_t hash)
{
    return {hash.high64, hash.low64};
}

// The value of a hexadecimal digit, 16 for any other character.
[[nodiscard]] u32 digitValue(char digit)
{
    if (digit >= '0' && digit <= '9')
    {
        return static_cast<u32>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return static_cast<u32>(digit - 'a') + 10;
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return static_cast<u32>(digit - 'A') + 10;
    }
    return 16;
}

} // namespace

std::string toString(const Hash128& hash)
{
    return std::format("{:016x}{:016x}", hash.high, hash.low);
}

std::optional<Hash128> hash128FromText(std::string_view text)
{
    if (text.size() != 32)
    {
        return std::nullopt;
    }
    Hash128 hash;
    for (usize i = 0; i < text.size(); ++i)
    {
        const u32 value = digitValue(text[i]);
        if (value > 15)
        {
            return std::nullopt;
        }
        u64& half = i < 16 ? hash.high : hash.low;
        half = (half << 4u) | value;
    }
    return hash;
}

u64 hash64(std::span<const std::byte> bytes)
{
    return XXH3_64bits(bytes.data(), bytes.size());
}

Hash128 hash128(std::span<const std::byte> bytes)
{
    return fromXxh(XXH3_128bits(bytes.data(), bytes.size()));
}

Hasher::Hasher() : m_state(std::make_unique<State>())
{
    KAY_ASSERT_MSG(m_state->xxh != nullptr, "Hasher: out of memory");
    XXH3_128bits_reset(m_state->xxh.get());
}

Hasher::~Hasher() = default;
Hasher::Hasher(Hasher&& other) noexcept = default;
Hasher& Hasher::operator=(Hasher&& other) noexcept = default;

void Hasher::addBytes(std::span<const std::byte> bytes)
{
    add(u64{bytes.size()});
    XXH3_128bits_update(m_state->xxh.get(), bytes.data(), bytes.size());
}

void Hasher::add(std::string_view text)
{
    addBytes(std::as_bytes(std::span(text)));
}

void Hasher::add(u32 value)
{
    XXH3_128bits_update(m_state->xxh.get(), &value, sizeof(value));
}

void Hasher::add(u64 value)
{
    XXH3_128bits_update(m_state->xxh.get(), &value, sizeof(value));
}

void Hasher::add(f32 value)
{
    add(std::bit_cast<u32>(value));
}

void Hasher::add(const Hash128& value)
{
    add(value.high);
    add(value.low);
}

Hash128 Hasher::finish() const
{
    return fromXxh(XXH3_128bits_digest(m_state->xxh.get()));
}

} // namespace kay
