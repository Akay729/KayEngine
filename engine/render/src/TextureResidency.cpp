// SPDX-License-Identifier: MIT
#include "kay/render/TextureResidency.h"

#include <algorithm>
#include <cmath>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"

namespace kay::render
{
namespace
{

// More than any texture has.
constexpr u32 kMaxLevels = 16;

// The smallest level that has a texel for each of the `side` pixels, or the tail.
[[nodiscard]] u32 levelForSide(const StreamedTextureDesc& texture, f32 side)
{
    if (!(side > 0.0f))
    {
        return texture.tail;
    }
    // The sides of an image that is not square cover pieces of the object of different lengths, as a rule:
    // what counts is the area.
    const f32 texels = std::sqrt(static_cast<f32>(texture.width) * static_cast<f32>(texture.height));
    if (side >= texels)
    {
        return 0;
    }
    return std::min(static_cast<u32>(std::log2(texels / side)), texture.tail);
}

// The largest level that `maxSide` allows, or the tail.
[[nodiscard]] u32 levelForLimit(const StreamedTextureDesc& texture, u32 maxSide)
{
    u32 level = 0;
    while (level < texture.tail && std::max(texture.width >> level, texture.height >> level) > maxSide)
    {
        ++level;
    }
    return level;
}

} // namespace

u64 streamedBytes(const StreamedTextureDesc& texture, u32 level)
{
    u64 bytes = 0;
    for (; level < texture.levelCount; ++level)
    {
        bytes += assets::pixelBytes(texture.format, std::max(1u, texture.width >> level),
                                    std::max(1u, texture.height >> level));
    }
    return bytes;
}

u32 TextureResidency::add(const StreamedTextureDesc& texture)
{
    m_textures.emplace_back();
    const u32 number = count() - 1;
    replace(number, texture);
    return number;
}

void TextureResidency::replace(u32 texture, const StreamedTextureDesc& desc)
{
    KAY_ASSERT_MSG(texture < count(), "TextureResidency: no texture has this number");
    KAY_ASSERT_MSG(desc.width > 0 && desc.height > 0 && desc.tail < desc.levelCount,
                   "StreamedTextureDesc: the tail is one of the levels");
    Texture& target = m_textures[texture];
    KAY_ASSERT_MSG(!isLoading(target), "TextureResidency::replace: the texture is loading");
    m_committedBytes -= target.desc.levelCount > 0 ? streamedBytes(target.desc, target.resident) : 0;
    target = {};
    target.desc = desc;
    target.resident = desc.tail;
    target.loading = desc.tail;
    target.needed = desc.tail;
    target.target = desc.tail;
    m_committedBytes += streamedBytes(desc, desc.tail);
}

void TextureResidency::want(u32 texture, f32 side, bool seen)
{
    KAY_ASSERT_MSG(texture < count(), "TextureResidency: no texture has this number");
    Texture& target = m_textures[texture];
    target.side = std::max(target.side, side);
    target.seen = target.seen || seen;
}

void TextureResidency::updateNeeds(u32 maxSide)
{
    for (Texture& texture : m_textures)
    {
        const u32 level = levelForSide(texture.desc, texture.side);
        if (level <= texture.needed || m_seconds - texture.neededTime > kHoldSeconds)
        {
            texture.needed = level;
            texture.neededTime = m_seconds;
        }
        texture.needed = std::max(texture.needed, levelForLimit(texture.desc, maxSide));
        if (texture.needed <= texture.resident)
        {
            texture.usedTime = m_seconds;
        }
        if (texture.seen)
        {
            texture.seenTime = m_seconds;
        }
        texture.side = 0.0f;
        texture.seen = false;
    }
}

u64 TextureResidency::applyBias(bool seen, u32 bias)
{
    u64 bytes = 0;
    for (Texture& texture : m_textures)
    {
        if (isSeen(texture) == seen)
        {
            texture.target = std::min(texture.needed + bias, texture.desc.tail);
        }
        bytes += streamedBytes(texture.desc, texture.target);
    }
    return bytes;
}

u64 TextureResidency::fitNeeds(u64 budget)
{
    m_bias = 0;
    applyBias(false, 0);
    u64 bytes = applyBias(true, 0);
    m_wantedBytes = bytes;
    for (const bool seen : {false, true})
    {
        u32 bias = 0;
        while (bytes > budget && bias < kMaxLevels)
        {
            ++bias;
            bytes = applyBias(seen, bias);
        }
        if (seen)
        {
            m_bias = bias;
        }
        if (bias == 0)
        {
            continue;
        }
        // A whole level less for all of them may leave room: some get theirs back, first those that have it
        // already, so that the choice stays the same from one plan to the next.
        for (const bool resident : {true, false})
        {
            for (Texture& texture : m_textures)
            {
                if (isSeen(texture) != seen || texture.target == texture.needed ||
                    (texture.resident < texture.target) != resident)
                {
                    continue;
                }
                const u64 more = streamedBytes(texture.desc, texture.target - 1) -
                                 streamedBytes(texture.desc, texture.target);
                if (bytes + more <= budget)
                {
                    bytes += more;
                    --texture.target;
                }
            }
        }
        if (bytes <= budget)
        {
            break;
        }
    }
    return bytes;
}

void TextureResidency::keepUnneeded(u32 maxSide, u64 room)
{
    m_order.clear();
    for (u32 i = 0; i < count(); ++i)
    {
        if (m_textures[i].resident < m_textures[i].target)
        {
            m_order.push_back(i);
        }
    }
    std::ranges::stable_sort(m_order, [this](u32 a, u32 b)
                             { return m_textures[a].usedTime > m_textures[b].usedTime; });
    for (const u32 i : m_order)
    {
        Texture& texture = m_textures[i];
        const u32 level = std::max(texture.resident, levelForLimit(texture.desc, maxSide));
        if (level >= texture.target)
        {
            continue;
        }
        const u64 more = streamedBytes(texture.desc, level) - streamedBytes(texture.desc, texture.target);
        if (more <= room)
        {
            room -= more;
            texture.target = level;
        }
    }
}

void TextureResidency::chooseChanges(const TextureLimits& limits)
{
    m_order.clear();
    for (u32 i = 0; i < count(); ++i)
    {
        const Texture& texture = m_textures[i];
        if (!isLoading(texture) && texture.target != texture.resident && !texture.isUnreadable)
        {
            m_order.push_back(i);
        }
    }
    const auto isBefore = [this](u32 left, u32 right)
    {
        const Texture& a = m_textures[left];
        const Texture& b = m_textures[right];
        // Those that make room, those that are seen, the most blurred.
        const bool aShrinks = a.target > a.resident;
        const bool bShrinks = b.target > b.resident;
        if (aShrinks != bShrinks)
        {
            return aShrinks;
        }
        if (isSeen(a) != isSeen(b))
        {
            return isSeen(a);
        }
        return !aShrinks && a.resident - a.target > b.resident - b.target;
    };
    std::ranges::stable_sort(m_order, isBefore);

    const bool canGrow = m_seconds - m_failedTime > kFailurePause;
    for (const u32 i : m_order)
    {
        Texture& texture = m_textures[i];
        const u64 before = streamedBytes(texture.desc, texture.resident);
        const u64 after = streamedBytes(texture.desc, texture.target);
        // In their order: a small one does not go ahead of a large one, which would never find its room.
        if (m_loadingCount > 0 && m_loadingBytes + after > limits.maxLoadingBytes)
        {
            break;
        }
        if (after > before)
        {
            if (!canGrow || m_committedBytes - before + after > limits.budgetBytes)
            {
                break;
            }
            m_committedBytes += after - before;
        }
        texture.loading = texture.target;
        m_loadingBytes += after;
        ++m_loadingCount;
        m_changes.push_back({i, texture.target});
    }
}

std::span<const TextureChange> TextureResidency::plan(const TextureLimits& limits, f64 seconds)
{
    KAY_PROFILE_ZONE("Plan textures");
    m_changes.clear();
    m_seconds = seconds;
    m_budgetBytes = limits.budgetBytes;
    updateNeeds(limits.maxSide);
    const u64 bytes = fitNeeds(limits.budgetBytes);
    keepUnneeded(limits.maxSide, limits.budgetBytes - std::min(limits.budgetBytes, bytes));
    chooseChanges(limits);
    return m_changes;
}

void TextureResidency::finished(u32 texture, TextureLoad result)
{
    KAY_ASSERT_MSG(texture < count(), "TextureResidency: no texture has this number");
    Texture& ended = m_textures[texture];
    KAY_ASSERT_MSG(isLoading(ended), "TextureResidency::finished: the texture is not loading");
    const u64 before = streamedBytes(ended.desc, ended.resident);
    const u64 after = streamedBytes(ended.desc, ended.loading);
    m_loadingBytes -= after;
    --m_loadingCount;
    m_committedBytes -= std::max(before, after);
    switch (result)
    {
        case TextureLoad::Done:
            ended.resident = ended.loading;
            ended.usedTime = m_seconds;
            break;
        case TextureLoad::Unreadable:
            ended.isUnreadable = true;
            break;
        case TextureLoad::NoMemory:
            m_failedTime = m_seconds;
            break;
    }
    ended.loading = ended.resident;
    m_committedBytes += result == TextureLoad::Done ? after : before;
}

u32 TextureResidency::residentLevel(u32 texture) const
{
    KAY_ASSERT_MSG(texture < count(), "TextureResidency: no texture has this number");
    return m_textures[texture].resident;
}

u32 TextureResidency::loadingLevel(u32 texture) const
{
    KAY_ASSERT_MSG(texture < count(), "TextureResidency: no texture has this number");
    return m_textures[texture].loading;
}

TextureResidencyStats TextureResidency::stats() const
{
    TextureResidencyStats stats;
    stats.textures = count();
    stats.loading = m_loadingCount;
    stats.bias = m_bias;
    stats.wantedBytes = m_wantedBytes;
    stats.budgetBytes = m_budgetBytes;
    for (const Texture& texture : m_textures)
    {
        stats.blurred += texture.resident > texture.needed ? 1 : 0;
        stats.residentBytes += streamedBytes(texture.desc, texture.resident);
    }
    return stats;
}

} // namespace kay::render
