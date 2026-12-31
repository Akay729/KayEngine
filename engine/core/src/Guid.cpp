// SPDX-License-Identifier: MIT
#include "kay/core/Guid.h"

#include <cerrno>
#include <system_error>

#if defined(__linux__)
#    include <unistd.h>
#else
#    include <random>
#endif

#include "kay/core/Assert.h"
#include "kay/core/Hash.h"

namespace kay
{

Guid createGuid()
{
    Guid guid;
#if defined(__linux__)
    // Up to 256 bytes at a time, it fails only on a kernel without the call.
    if (::getentropy(&guid, sizeof(guid)) != 0)
    {
        panic("Cannot get random numbers from the system: {}", std::generic_category().message(errno));
    }
#else
    std::random_device device; // the generator of the system, in the supported standard libraries
    guid.high = (u64{device()} << 32u) | device();
    guid.low = (u64{device()} << 32u) | device();
#endif
    // Marked as a random UUID (RFC 9562, version 4), so other programs can tell what it is; it is then never
    // all zero.
    guid.high = (guid.high & ~u64{0xF000}) | u64{0x4000};
    guid.low = (guid.low & ~(u64{3} << 62u)) | (u64{2} << 62u);
    return guid;
}

Guid derivedGuid(const Guid& parent, std::string_view kind, std::string_view part)
{
    Hasher hasher;
    hasher.add(parent.high);
    hasher.add(parent.low);
    hasher.add(kind);
    hasher.add(part);
    const Hash128 hash = hasher.finish();
    // The same mark, with version 8: a name made by the application's own rule.
    return {(hash.high & ~u64{0xF000}) | u64{0x8000}, (hash.low & ~(u64{3} << 62u)) | (u64{2} << 62u)};
}

std::string toString(const Guid& guid)
{
    return toString(Hash128{guid.high, guid.low});
}

std::optional<Guid> guidFromText(std::string_view text)
{
    const std::optional<Hash128> value = hash128FromText(text);
    if (!value || (value->high | value->low) == 0)
    {
        return std::nullopt;
    }
    return Guid{value->high, value->low};
}

} // namespace kay
