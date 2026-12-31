// SPDX-License-Identifier: MIT
// kay/core/Hash.h and kay/core/Guid.h.
#include <array>
#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

using kay::Guid;
using kay::Hash128;
using kay::Hasher;

namespace
{

[[nodiscard]] std::span<const std::byte> bytesOf(std::string_view text)
{
    return std::as_bytes(std::span(text));
}

} // namespace

TEST_CASE("Hash: the values of XXH3, which files keep")
{
    // Of the empty input, from the reference implementation.
    CHECK(kay::hash64({}) == 0x2D06800538D394C2ull);
    CHECK(kay::toString(kay::hash128({})) == "99aa06d3014798d86001c324468d497f");
    CHECK(kay::hash64(bytesOf("a")) != kay::hash64(bytesOf("b")));
    CHECK((kay::hash128(bytesOf("a")) != kay::hash128(bytesOf("b"))));
}

TEST_CASE("Hash: as a text and back")
{
    const Hash128 hash{0x0123456789ABCDEFull, 0xFEDCBA9876543210ull};
    CHECK(kay::toString(hash) == "0123456789abcdeffedcba9876543210");
    CHECK((kay::hash128FromText("0123456789ABCDEFfedcba9876543210") == hash));
    CHECK((kay::hash128FromText(kay::toString(Hash128{})) == Hash128{}));
    for (const std::string_view text :
         {"", "0123", "0123456789abcdeffedcba987654321", "0123456789abcdeffedcba98765432100",
          "0123456789abcdeffedcba987654321g", "0x23456789abcdeffedcba9876543210"})
    {
        CAPTURE(text);
        CHECK_FALSE(kay::hash128FromText(text).has_value());
    }
}

TEST_CASE("Hasher: the pieces and their order make the hash")
{
    const auto hashOf = [](auto... pieces)
    {
        Hasher hasher;
        (hasher.add(pieces), ...);
        return hasher.finish();
    };
    CHECK((hashOf("ab", kay::u32{1}) == hashOf("ab", kay::u32{1})));
    CHECK((hashOf("ab", "c") != hashOf("a", "bc")));
    CHECK((hashOf("a", "b") != hashOf("b", "a")));
    CHECK((hashOf(kay::u32{1}) != hashOf(kay::u64{1})));
    CHECK((hashOf(1.0f) != hashOf(-1.0f)));
    CHECK((hashOf(Hash128{1, 2}) != hashOf(Hash128{2, 1})));

    // finish can be called along the way.
    Hasher hasher;
    hasher.add("one");
    const Hash128 first = hasher.finish();
    CHECK((hasher.finish() == first));
    hasher.add("two");
    CHECK((hasher.finish() == hashOf("one", "two")));
}

TEST_CASE("Guid: new ones differ, and texts read back")
{
    std::set<Guid> guids;
    for (int i = 0; i < 100; ++i)
    {
        const Guid guid = kay::createGuid();
        CHECK(guid.isValid());
        CHECK((kay::guidFromText(kay::toString(guid)) == guid));
        guids.insert(guid);
    }
    CHECK(guids.size() == 100);
    CHECK_FALSE(Guid{}.isValid());
    CHECK_FALSE(kay::guidFromText("00000000000000000000000000000000").has_value());
    CHECK_FALSE(kay::guidFromText("not a guid").has_value());
}

TEST_CASE("Guid: a derived one depends only on its parent, its kind and its part")
{
    const Guid parent{0x0123456789AB4DEFull, 0x8EDCBA9876543210ull};
    const Guid mesh = kay::derivedGuid(parent, "mesh", "Chair");
    CHECK((kay::derivedGuid(parent, "mesh", "Chair") == mesh));
    CHECK((kay::derivedGuid(parent, "image", "Chair") != mesh));
    CHECK((kay::derivedGuid(parent, "mesh", "Table") != mesh));
    CHECK((kay::derivedGuid(kay::createGuid(), "mesh", "Chair") != mesh));
    // The files of the cooked content have this name: it must not change with the engine.
    CHECK(kay::toString(mesh) == "a06ddb7bc01c8e7d890a1c96490650ad");
}
