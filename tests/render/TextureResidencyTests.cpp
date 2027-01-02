// SPDX-License-Identifier: MIT
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/Image.h"
#include "kay/core/Types.h"
#include "kay/render/TextureResidency.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::render::streamedBytes;
using kay::render::StreamedTextureDesc;
using kay::render::TextureChange;
using kay::render::TextureLimits;
using kay::render::TextureLoad;
using kay::render::TextureResidency;

constexpr u32 kTail = 4; // 64 pixels of 1024

// 1024 x 1024 in BC7, a byte for each pixel, of which the levels from 64 x 64 on are always there.
[[nodiscard]] StreamedTextureDesc largeTexture()
{
    StreamedTextureDesc desc;
    desc.width = 1024;
    desc.height = 1024;
    desc.levelCount = 11;
    desc.format = kay::assets::PixelFormat::Bc7;
    desc.tail = kTail;
    return desc;
}

[[nodiscard]] TextureLimits limitsOf(u64 budget)
{
    TextureLimits limits;
    limits.budgetBytes = budget;
    limits.maxSide = 2048;
    return limits;
}

[[nodiscard]] TextureLimits noLimits()
{
    return limitsOf(u64{1} << 40);
}

// Plans, and everything that it asks for arrives at once; until it asks for nothing more.
void settle(TextureResidency& residency, const TextureLimits& limits, f64 seconds,
            const std::vector<f32>& sides, u32 seen = 0xFFFF'FFFF)
{
    for (u32 turn = 0; turn < 100; ++turn)
    {
        for (u32 i = 0; i < sides.size(); ++i)
        {
            residency.want(i, sides[i], (seen >> i & 1) != 0);
        }
        const std::span<const TextureChange> changes = residency.plan(limits, seconds);
        if (changes.empty())
        {
            return;
        }
        for (const TextureChange& change : std::vector(changes.begin(), changes.end()))
        {
            residency.finished(change.texture, TextureLoad::Done);
        }
        CHECK(residency.committedBytes() <= limits.budgetBytes);
    }
    FAIL("it never stops asking");
}

} // namespace

TEST_CASE("render::streamedBytes: a level and all the smaller ones")
{
    const StreamedTextureDesc texture = largeTexture();
    CHECK(streamedBytes(texture, 10) == 16);
    CHECK(streamedBytes(texture, 9) == 32);
    CHECK(streamedBytes(texture, 8) == 48); // 4 x 4: one block too
    CHECK(streamedBytes(texture, 7) == 48 + 64);
    CHECK(streamedBytes(texture, 0) - streamedBytes(texture, 1) == 1024 * 1024);
}

TEST_CASE("render::TextureResidency: a texture gets a texel for each pixel, and no more")
{
    struct Case
    {
        f32 side;
        u32 level;
    };
    for (const Case& expected :
         {Case{5000.0f, 0}, Case{1024.0f, 0}, Case{1023.0f, 0}, Case{513.0f, 0}, Case{512.0f, 1},
          Case{300.0f, 1}, Case{256.0f, 2}, Case{70.0f, 3}, Case{10.0f, kTail}, Case{0.0f, kTail}})
    {
        CAPTURE(expected.side);
        TextureResidency residency;
        const u32 texture = residency.add(largeTexture());
        CHECK(residency.residentLevel(texture) == kTail);
        settle(residency, noLimits(), 1.0, {expected.side});
        CHECK(residency.residentLevel(texture) == expected.level);
    }
}

TEST_CASE("render::TextureResidency: the largest of the sizes wanted counts, and the limit of the settings")
{
    TextureResidency residency;
    const u32 texture = residency.add(largeTexture());
    TextureLimits limits = noLimits();
    limits.maxSide = 512;
    residency.want(texture, 200.0f, true);
    residency.want(texture, 4000.0f, false);
    residency.want(texture, 100.0f, true);
    const std::span<const TextureChange> changes = residency.plan(limits, 1.0);
    REQUIRE(changes.size() == 1);
    CHECK((changes[0] == TextureChange{texture, 1}));
    CHECK(residency.loadingLevel(texture) == 1);
    CHECK(residency.residentLevel(texture) == kTail);
    // Nobody asks twice for what is on its way.
    residency.want(texture, 4000.0f, false);
    CHECK(residency.plan(limits, 1.1).empty());
    CHECK(residency.stats().loading == 1);
    CHECK(residency.stats().blurred == 1);
    residency.finished(texture, TextureLoad::Done);
    CHECK(residency.residentLevel(texture) == 1);

    // A lower limit takes the level away even when there is room.
    limits.maxSide = 256;
    settle(residency, limits, 1.2, {4000.0f});
    CHECK(residency.residentLevel(texture) == 2);
    CHECK(residency.stats().blurred == 0);
}

TEST_CASE("render::TextureResidency: what is not needed any more stays while there is room")
{
    TextureResidency residency;
    for (u32 i = 0; i < 3; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
    }
    const u64 whole = streamedBytes(largeTexture(), 0);
    const TextureLimits limits = limitsOf(2 * whole + streamedBytes(largeTexture(), 1));
    settle(residency, limits, 1.0, {2000.0f, 0.0f, 0.0f});
    settle(residency, limits, 5.0, {0.0f, 2000.0f, 0.0f});
    CHECK(residency.residentLevel(0) == 0); // needed by nobody since the second 1
    CHECK(residency.residentLevel(1) == 0);

    // The third needs room: the first goes, which has not been needed for longer.
    settle(residency, limits, 10.0, {0.0f, 0.0f, 2000.0f});
    CHECK(residency.residentLevel(0) == kTail);
    CHECK(residency.residentLevel(1) == 0);
    CHECK(residency.residentLevel(2) == 0);
}

TEST_CASE("render::TextureResidency: what is seen comes before what is near but out of sight")
{
    TextureResidency residency;
    for (u32 i = 0; i < 2; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
    }
    residency.want(0, 2000.0f, false);
    residency.want(1, 2000.0f, true);
    TextureLimits limits = noLimits();
    limits.maxLoadingBytes = 1; // one at a time
    std::span<const TextureChange> changes = residency.plan(limits, 1.0);
    REQUIRE(changes.size() == 1);
    CHECK((changes[0] == TextureChange{1, 0}));
    residency.finished(1, TextureLoad::Done);

    // With room for one alone, the other has what is left.
    const u64 budget = streamedBytes(largeTexture(), 0) + streamedBytes(largeTexture(), 2);
    settle(residency, limitsOf(budget), 1.1, {2000.0f, 2000.0f}, 0b10);
    CHECK(residency.residentLevel(0) == 2);
    CHECK(residency.residentLevel(1) == 0);
    CHECK(residency.stats().bias == 0);
    CHECK(residency.stats().blurred == 1);
}

TEST_CASE("render::TextureResidency: without room everything loses the same number of levels")
{
    TextureResidency residency;
    std::vector<f32> sides;
    for (u32 i = 0; i < 8; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
        sides.push_back(i < 6 ? 2000.0f : 500.0f);
    }
    // All of them one level less, and room for one of the six to have it back.
    const u64 budget = 7 * streamedBytes(largeTexture(), 1) + 3 * streamedBytes(largeTexture(), 2) +
                       streamedBytes(largeTexture(), 0) - streamedBytes(largeTexture(), 1);
    settle(residency, limitsOf(budget), 1.0, sides);
    u32 whole = 0;
    for (u32 i = 0; i < 6; ++i)
    {
        CHECK(residency.residentLevel(i) <= 1);
        whole += residency.residentLevel(i) == 0 ? 1u : 0u;
    }
    CHECK(whole == 1);
    CHECK(residency.residentLevel(6) <= 2);
    CHECK(residency.stats().bias == 1);
    CHECK(residency.stats().wantedBytes > budget);
    CHECK(residency.stats().residentBytes <= budget);

    // The same needs give the same answer, for as long as it takes.
    for (f64 seconds = 1.1; seconds < 30.0; seconds += 0.1)
    {
        for (u32 i = 0; i < sides.size(); ++i)
        {
            residency.want(i, sides[i], true);
        }
        CHECK(residency.plan(limitsOf(budget), seconds).empty());
    }
}

TEST_CASE("render::TextureResidency: a camera that moves back and forth loads nothing again")
{
    TextureResidency residency;
    for (u32 i = 0; i < 2; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
    }
    // Room for one of them whole: the first, until it has not needed it for a while.
    const u64 budget = streamedBytes(largeTexture(), 0) + streamedBytes(largeTexture(), 1);
    settle(residency, limitsOf(budget), 1.0, {1000.0f, 500.0f});
    u32 changes = 0;
    for (u32 i = 0; i < 100; ++i)
    {
        residency.want(0, i % 10 < 5 ? 500.0f : 1000.0f, true);
        residency.want(1, 500.0f, true);
        changes += static_cast<u32>(residency.plan(limitsOf(budget), 1.0 + 0.1 * i).size());
    }
    CHECK(changes == 0);
    // Now the second one needs it, and the first does not any more.
    settle(residency, limitsOf(budget), 11.5, {500.0f, 1000.0f});
    settle(residency, limitsOf(budget), 11.5 + 2.0 * TextureResidency::kHoldSeconds, {500.0f, 1000.0f});
    CHECK(residency.residentLevel(0) == 1);
    CHECK(residency.residentLevel(1) == 0);
}

TEST_CASE("render::TextureResidency: a budget smaller than the tails takes everything back to them")
{
    TextureResidency residency;
    for (u32 i = 0; i < 4; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
    }
    settle(residency, noLimits(), 1.0, {2000.0f, 2000.0f, 300.0f, 0.0f});
    for (u32 turn = 0; turn < 4; ++turn)
    {
        for (u32 i = 0; i < 4; ++i)
        {
            residency.want(i, 2000.0f, true);
        }
        const std::span<const TextureChange> changes = residency.plan(limitsOf(1000), 1.5);
        for (const TextureChange& change : std::vector(changes.begin(), changes.end()))
        {
            residency.finished(change.texture, TextureLoad::Done);
        }
    }
    for (u32 i = 0; i < 4; ++i)
    {
        CHECK(residency.residentLevel(i) == kTail);
    }
}

TEST_CASE("render::TextureResidency: a load that fails")
{
    TextureResidency residency;
    for (u32 i = 0; i < 2; ++i)
    {
        static_cast<void>(residency.add(largeTexture()));
    }
    const u64 tails = residency.committedBytes();
    const auto plan = [&residency](f64 seconds)
    {
        residency.want(0, 2000.0f, true);
        residency.want(1, 2000.0f, true);
        return residency.plan(noLimits(), seconds).size();
    };
    REQUIRE(plan(1.0) == 2);
    residency.finished(0, TextureLoad::NoMemory);
    residency.finished(1, TextureLoad::Unreadable);
    CHECK(residency.committedBytes() == tails);
    CHECK(residency.stats().loading == 0);
    CHECK(plan(2.0) == 0); // not at every frame
    // The one that cannot be read stays as it is, until its file is another.
    REQUIRE(plan(1.5 + TextureResidency::kFailurePause) == 1);
    residency.finished(0, TextureLoad::Done);
    CHECK(residency.residentLevel(0) == 0);
    CHECK(residency.residentLevel(1) == kTail);
    CHECK(plan(30.0) == 0);
    StreamedTextureDesc other = largeTexture();
    other.width = 512;
    other.levelCount = 10;
    other.tail = 3;
    residency.replace(1, other);
    REQUIRE(plan(31.0) == 1);
    residency.finished(1, TextureLoad::Done);
    CHECK(residency.residentLevel(1) == 0);
    CHECK(residency.committedBytes() == streamedBytes(largeTexture(), 0) + streamedBytes(other, 0));
}
