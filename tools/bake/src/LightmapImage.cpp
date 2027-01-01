// SPDX-License-Identifier: MIT
#include "kay/bake/LightmapImage.h"

#include <algorithm>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"

namespace kay::bake
{

namespace
{

using math::Vec3;

// Spreads the light over the texels without one, one ring of texels at a time. Every ring is computed from
// the ones before it alone, so the order of the texels does not matter.
class Spreader
{
public:
    explicit Spreader(LightmapImage& image)
        : m_image(image), m_known(image.states.size()), m_isWaiting(image.states.size(), false)
    {
        for (usize i = 0; i < m_known.size(); ++i)
        {
            m_known[i] = image.states[i] == TexelState::Lit;
        }
    }

    // To the texels of that state, at most `rings` texels away.
    void spread(TexelState state, u32 rings)
    {
        std::vector<Filled> ring;
        for (u32 y = 0; y < m_image.height; ++y)
        {
            for (u32 x = 0; x < m_image.width; ++x)
            {
                addIfReached(x, y, state, ring);
            }
        }
        std::vector<Filled> next;
        for (u32 i = 0; i < rings && !ring.empty(); ++i)
        {
            for (const Filled& texel : ring)
            {
                const usize index = indexOf(texel.x, texel.y);
                m_image.light[index] = texel.light;
                m_image.direction[index] = texel.direction;
                m_known[index] = true;
                m_isWaiting[index] = false;
            }
            next.clear();
            for (const Filled& texel : ring)
            {
                forEachNeighbor(texel.x, texel.y,
                                [&](u32 x, u32 y, bool) { addIfReached(x, y, state, next); });
            }
            std::swap(ring, next);
        }
        for (const Filled& texel : ring)
        {
            m_isWaiting[indexOf(texel.x, texel.y)] = false;
        }
    }

    // The texels of that state that no light has reached give their black to those around them.
    void leaveBlack(TexelState state)
    {
        for (usize i = 0; i < m_known.size(); ++i)
        {
            m_known[i] = m_known[i] || m_image.states[i] == state;
        }
    }

private:
    struct Filled
    {
        u32 x = 0;
        u32 y = 0;
        Vec3 light{0.0f};
        Vec3 direction{0.0f};
    };

    [[nodiscard]] usize indexOf(u32 x, u32 y) const { return usize{y} * m_image.width + x; }

    template <typename Visit>
    void forEachNeighbor(u32 x, u32 y, Visit&& visit) const
    {
        for (u32 row = y > 0 ? y - 1 : 0; row <= y + 1 && row < m_image.height; ++row)
        {
            for (u32 column = x > 0 ? x - 1 : 0; column <= x + 1 && column < m_image.width; ++column)
            {
                if (row != y || column != x)
                {
                    visit(column, row, row != y && column != x);
                }
            }
        }
    }

    // Adds the texel with the average of its neighbors that have a light, when it is of that state and there
    // is one.
    void addIfReached(u32 x, u32 y, TexelState state, std::vector<Filled>& ring)
    {
        const usize index = indexOf(x, y);
        if (m_image.states[index] != state || m_known[index] || m_isWaiting[index])
        {
            return;
        }
        Filled texel{x, y};
        f32 weights = 0.0f;
        forEachNeighbor(x, y,
                        [&](u32 column, u32 row, bool isDiagonal)
                        {
                            const usize neighbor = indexOf(column, row);
                            if (m_known[neighbor])
                            {
                                const f32 weight = isDiagonal ? 0.5f : 1.0f;
                                texel.light += m_image.light[neighbor] * weight;
                                texel.direction += m_image.direction[neighbor] * weight;
                                weights += weight;
                            }
                        });
        if (weights > 0.0f)
        {
            texel.light /= weights;
            texel.direction /= weights;
            ring.push_back(texel);
            m_isWaiting[index] = true;
        }
    }

    LightmapImage& m_image;
    std::vector<bool> m_known;     // has a light
    std::vector<bool> m_isWaiting; // is in a ring already
};

// A texel whose neighbors have found a light with more paths than these, on average, has not missed it by
// chance: that happens to one in e^6 = 403.
constexpr f32 kMostPathsMissed = 6.0f;

// Makes Lit the texels that are Dark only by chance. `litPaths`: TexelLight::litPaths of each texel of the
// page.
void lightMissedTexels(LightmapImage& image, std::span<const u32> litPaths)
{
    if (std::ranges::find(image.states, TexelState::Dark) == image.states.end())
    {
        return;
    }
    const LightmapCharts charts = findCharts(image);
    std::vector<std::pair<usize, Vec3>> missed; // with the direction of the light around them
    for (u32 y = 0; y < image.height; ++y)
    {
        for (u32 x = 0; x < image.width; ++x)
        {
            const usize index = usize{y} * image.width + x;
            if (image.states[index] != TexelState::Dark)
            {
                continue;
            }
            f32 texels = 0.0f;
            f32 paths = 0.0f;
            f32 brightness = 0.0f;
            Vec3 direction(0.0f);
            const u32 lastRow = std::min(y + kLightmapFillReach, image.height - 1);
            const u32 lastColumn = std::min(x + kLightmapFillReach, image.width - 1);
            for (u32 row = y - std::min(y, kLightmapFillReach); row <= lastRow; ++row)
            {
                for (u32 column = x - std::min(x, kLightmapFillReach); column <= lastColumn; ++column)
                {
                    const usize other = usize{row} * image.width + column;
                    if (image.states[other] == TexelState::Lit &&
                        charts.texels[other] == charts.texels[index])
                    {
                        const f32 weight = luminance(image.light[other]);
                        texels += 1.0f;
                        paths += static_cast<f32>(litPaths[other]);
                        brightness += weight;
                        direction += image.direction[other] * weight;
                    }
                }
            }
            if (texels > 0.0f && paths <= kMostPathsMissed * texels)
            {
                missed.emplace_back(index, brightness > 0.0f ? direction / brightness : Vec3(0.0f));
            }
        }
    }
    for (const auto& [index, direction] : missed)
    {
        image.states[index] = TexelState::Lit;
        image.direction[index] = direction;
    }
}

} // namespace

f32 luminance(const Vec3& color)
{
    return glm::dot(color, Vec3(0.2126f, 0.7152f, 0.0722f));
}

LightmapCharts findCharts(const LightmapImage& image)
{
    LightmapCharts charts;
    charts.texels.assign(image.states.size(), LightmapCharts::kNone);
    std::vector<usize> open;
    for (usize i = 0; i < charts.texels.size(); ++i)
    {
        if (image.states[i] == TexelState::Free || charts.texels[i] != LightmapCharts::kNone)
        {
            continue;
        }
        charts.texels[i] = charts.count;
        open.push_back(i);
        while (!open.empty())
        {
            const usize texel = open.back();
            open.pop_back();
            const auto x = static_cast<u32>(texel % image.width);
            const auto y = static_cast<u32>(texel / image.width);
            for (u32 row = y > 0 ? y - 1 : 0; row <= y + 1 && row < image.height; ++row)
            {
                for (u32 column = x > 0 ? x - 1 : 0; column <= x + 1 && column < image.width; ++column)
                {
                    const usize next = usize{row} * image.width + column;
                    if (image.states[next] != TexelState::Free &&
                        charts.texels[next] == LightmapCharts::kNone)
                    {
                        charts.texels[next] = charts.count;
                        open.push_back(next);
                    }
                }
            }
        }
        ++charts.count;
    }
    return charts;
}

LightmapImage buildLightmapImage(const LightmapSize& size, std::span<const LightmapTexel> texels,
                                 std::span<const TexelLight> light)
{
    KAY_ASSERT(texels.size() == light.size());
    LightmapImage image;
    image.width = size.width;
    image.height = size.height;
    const usize count = usize{size.width} * size.height;
    image.light.assign(count, Vec3(0.0f));
    image.direction.assign(count, Vec3(0.0f));
    image.states.assign(count, TexelState::Free);
    std::vector<u32> litPaths(count, 0);
    for (usize i = 0; i < texels.size(); ++i)
    {
        KAY_ASSERT(texels[i].x < size.width && texels[i].y < size.height);
        const usize index = image.indexOf(texels[i]);
        if (light[i].insideFraction > kHiddenFraction)
        {
            image.states[index] = TexelState::Hidden;
            continue;
        }
        if (light[i].direct == Vec3(0.0f) && light[i].indirect == Vec3(0.0f))
        {
            image.states[index] = TexelState::Dark;
            continue;
        }
        image.states[index] = TexelState::Lit;
        image.light[index] = light[i].indirect;
        image.direction[index] = light[i].indirectDirection;
        litPaths[index] = light[i].litPaths;
    }
    lightMissedTexels(image, litPaths);
    return image;
}

void addDirectLight(LightmapImage& image, std::span<const LightmapTexel> texels,
                    std::span<const TexelLight> light)
{
    KAY_ASSERT(texels.size() == light.size());
    for (usize i = 0; i < texels.size(); ++i)
    {
        const usize index = image.indexOf(texels[i]);
        if (image.states[index] != TexelState::Lit)
        {
            continue;
        }
        const f32 before = luminance(image.light[index]);
        const f32 added = luminance(light[i].direct);
        if (added > 0.0f)
        {
            image.direction[index] =
                (image.direction[index] * before + light[i].directDirection * added) / (before + added);
            image.light[index] += light[i].direct;
        }
    }
}

void fillLightmap(LightmapImage& image)
{
    KAY_PROFILE_ZONE("Fill lightmap");
    for (usize i = 0; i < image.states.size(); ++i)
    {
        if (image.states[i] != TexelState::Lit)
        {
            image.light[i] = Vec3(0.0f);
            image.direction[i] = Vec3(0.0f);
        }
    }
    Spreader spreader(image);
    // The charts have free texels all around, so the light goes from one texel with a surface to the next
    // without leaving its chart, and the sum of the sides is more than the longest way.
    spreader.spread(TexelState::Dark, kLightmapFillReach);
    // The others are as black as they look, and the light of the chart beside them must not show on them.
    spreader.leaveBlack(TexelState::Dark);
    spreader.spread(TexelState::Hidden, image.width * image.height);
    spreader.spread(TexelState::Free, kLightmapFillReach);
}

} // namespace kay::bake
