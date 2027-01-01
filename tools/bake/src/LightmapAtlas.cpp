// SPDX-License-Identifier: MIT
#include "kay/bake/LightmapAtlas.h"

#include <algorithm>
#include <numeric>
#include <tuple>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace kay::bake
{
namespace
{

[[nodiscard]] u32 blocksOf(u32 texels)
{
    return (texels + kLightmapBlockSide - 1) / kLightmapBlockSide;
}

// A page while it is being filled, in blocks: what is under the skyline, the lowest free block of each
// column, is taken.
class OpenPage
{
public:
    explicit OpenPage(u32 side) : m_side(side), m_skyline(side, 0), m_candidates(side) {}

    struct Place
    {
        u32 x = 0;
        u32 y = 0;
    };

    // The place for a rectangle that leaves the skyline lowest, and among those the one with the fewest
    // blocks lost under it, and then the leftmost. nullopt when there is no room.
    [[nodiscard]] std::optional<Place> find(u32 width, u32 height)
    {
        if (width > m_side || m_lowest + height > m_side)
        {
            return std::nullopt;
        }
        std::optional<Place> best;
        u64 bestLost = 0;
        u64 under = 0; // the sum of the skyline under the rectangle
        // The columns under the rectangle that can still be the highest one, from the highest: the window
        // moves to the right, and a column counts until a higher one comes or the window leaves it.
        usize first = 0;
        usize end = 0;
        for (u32 column = 0; column < m_side; ++column)
        {
            under += m_skyline[column];
            while (end > first && m_skyline[m_candidates[end - 1]] <= m_skyline[column])
            {
                --end;
            }
            m_candidates[end++] = column;
            if (column + 1 < width)
            {
                continue;
            }
            const u32 x = column + 1 - width;
            if (m_candidates[first] < x)
            {
                ++first;
            }
            const u32 y = m_skyline[m_candidates[first]];
            const u64 lost = u64{y} * width - under;
            if (y + height <= m_side && (!best || std::tie(y, lost) < std::tie(best->y, bestLost)))
            {
                best = Place{x, y};
                bestLost = lost;
            }
            under -= m_skyline[x];
        }
        return best;
    }

    void take(const Place& place, u32 width, u32 height)
    {
        std::fill_n(m_skyline.begin() + place.x, width, place.y + height);
        m_lowest = *std::ranges::min_element(m_skyline);
        m_used.width = std::max(m_used.width, (place.x + width) * kLightmapBlockSide);
        m_used.height = std::max(m_used.height, (place.y + height) * kLightmapBlockSide);
    }

    // What the rectangles use, in texels.
    [[nodiscard]] const LightmapSize& used() const { return m_used; }

private:
    u32 m_side;
    u32 m_lowest = 0;
    std::vector<u32> m_skyline;
    std::vector<u32> m_candidates; // only for find
    LightmapSize m_used;
};

} // namespace

std::optional<LightmapAtlas> packLightmaps(std::span<const LightmapSize> sizes, u32 pageSide)
{
    KAY_PROFILE_ZONE("Pack lightmaps");
    KAY_ASSERT_MSG(pageSide > 0 && pageSide % kLightmapBlockSide == 0,
                   "packLightmaps: the side of a page is a multiple of that of a block");
    LightmapAtlas atlas;
    atlas.regions.resize(sizes.size());
    std::vector<u32> order; // from the highest
    order.reserve(sizes.size());
    for (u32 i = 0; i < sizes.size(); ++i)
    {
        const LightmapSize& size = sizes[i];
        if (size.width == 0 || size.height == 0)
        {
            continue;
        }
        if (size.width > pageSide || size.height > pageSide)
        {
            logError("The lightmap number {}, of {} x {} texels, does not fit a page of {}", i, size.width,
                     size.height, pageSide);
            return std::nullopt;
        }
        order.push_back(i);
    }
    std::ranges::sort(order,
                      [&sizes](u32 a, u32 b)
                      {
                          // From the highest, then from the widest, then as they come.
                          return std::tie(sizes[b].height, sizes[b].width, a) <
                                 std::tie(sizes[a].height, sizes[a].width, b);
                      });

    std::vector<OpenPage> pages;
    for (const u32 i : order)
    {
        const LightmapSize& size = sizes[i];
        const u32 width = blocksOf(size.width);
        const u32 height = blocksOf(size.height);
        std::optional<OpenPage::Place> place;
        u32 page = 0;
        while (page < pages.size() && !(place = pages[page].find(width, height)))
        {
            ++page;
        }
        if (!place)
        {
            place = pages.emplace_back(pageSide / kLightmapBlockSide).find(width, height);
            KAY_ASSERT(place.has_value());
        }
        pages[page].take(*place, width, height);
        atlas.regions[i] = {page, place->x * kLightmapBlockSide, place->y * kLightmapBlockSide, size.width,
                            size.height};
    }
    atlas.pages.reserve(pages.size());
    for (const OpenPage& page : pages)
    {
        atlas.pages.push_back(page.used());
    }
    return atlas;
}

std::optional<LightmapAtlas> buildLightmapAtlas(const scene::Level& level, const assets::SceneAsset& asset)
{
    KAY_ASSERT_MSG(asset.nodes.size() == level.nodes.size(),
                   "buildLightmapAtlas: the asset is not the one of the level");
    const std::vector<bool> lit = scene::lightmapNodes(level);
    std::vector<LightmapSize> sizes(level.nodes.size());
    u32 missing = 0;
    usize firstMissing = 0;
    for (usize i = 0; i < sizes.size(); ++i)
    {
        if (!lit[i] || asset.nodes[i].mesh == assets::kNoIndex)
        {
            continue;
        }
        const assets::SceneMesh& mesh = asset.meshes[asset.nodes[i].mesh];
        if (mesh.lightmap.isEmpty())
        {
            firstMissing = missing == 0 ? i : firstMissing;
            ++missing;
            continue;
        }
        sizes[i] = {mesh.lightmap.width, mesh.lightmap.height};
    }
    if (missing > 0)
    {
        logWarn(
            "{} nodes have no lightmap, because their meshes have no layout for it: the first is {} ('{}'). "
            "kay-cook makes the layouts, for the levels of the content folder",
            missing, level.nodes[firstMissing].id, level.nodes[firstMissing].name);
    }
    return packLightmaps(sizes, level.lightmaps.pageSide);
}

} // namespace kay::bake
