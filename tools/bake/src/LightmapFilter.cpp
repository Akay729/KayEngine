// SPDX-License-Identifier: MIT
#include "kay/bake/LightmapFilter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"

namespace kay::bake
{

namespace
{

using math::Vec3;

// How far the functions look, in texels. The cells are as large as the farthest.
constexpr f32 kReach = 6.0f;
constexpr f32 kFireflyReach = 2.4f; // 18 texels of a wall
constexpr f32 kDarkReach = 2.0f;

// Two texels are on the same plane when each is less than this from the plane of the other, in meters: more
// than the relief of a door, less than the depth of a shelf.
constexpr f32 kPlaneDistance = 0.03f;
// The least cosine of the angle between the normals of two neighbors: 45 degrees.
constexpr f32 kSameSide = 0.7f;

// A firefly is brighter than the third of its neighbors, from the brightest, times this. The first two can be
// fireflies too; where the light really changes so fast, near a lamp, there are more than two.
constexpr usize kFireflyRank = 3;
constexpr f32 kFireflyFactor = 2.0f;

// The rounds of `smooth`: how far they look, and how different two lights can be, as the logarithm of their
// ratio. The first round, narrow, dissolves the spots without taking an edge for one; the second looks far,
// and compares the lights that the first has cleaned.
struct Round
{
    f32 reach = 0.0f; // texels
    f32 difference = 0.0f;
};
constexpr std::array<Round, 2> kRounds{{{2.0f, 0.8f}, {kReach, 0.4f}}};
// Below this light, in lux, every light is as dark as the others.
constexpr f32 kDark = 0.05f;
// Two lights that differ by this many times the difference of the round do not mix at all.
constexpr f32 kMostDifference = 3.0f;

// What the functions ask of a texel, in the order of the cells.
struct Point
{
    Vec3 position{0.0f};
    f32 coverage = 0.0f;
    Vec3 normal{0.0f};    // interpolated, as the light is
    u32 pixel = 0;        // in the image
    Vec3 geometric{0.0f}; // of the triangle
    u32 node = 0;
};

struct Cell
{
    std::array<i32, 3> at{};
    u32 first = 0; // its points
    u32 count = 0;
};

// 1 where the texel is, and 0 at the end of the reach.
[[nodiscard]] f32 falloff(f32 distanceSquared, f32 reach)
{
    const f32 rest = 1.0f - distanceSquared / (reach * reach);
    return rest * rest;
}

// A neighbor that the surface fills counts more than one that it only touches, which still has a light.
[[nodiscard]] f32 areaOf(const Point& point)
{
    return point.coverage + 0.05f;
}

[[nodiscard]] f32 logLight(const Vec3& light)
{
    return std::log(luminance(light) + kDark);
}

} // namespace

struct LightmapFilter::Impl
{
    f32 texelSize = 0.0f;
    JobSystem* jobs = nullptr;
    std::vector<Point> points;
    std::vector<Cell> cells; // sorted by `at`

    // Calls `function` with each point, by its index, and the indices of those in the cells around it.
    template <typename Function>
    void forEachPoint(Function&& function) const;

    // Calls `visit` with the index of each point less than `reach` texels from `point`, on its plane and on
    // its side, and the square of the distance between them. It is the same seen from either of the two.
    template <typename Visit>
    void forEachNeighbor(u32 point, std::span<const u32> around, f32 reach, Visit&& visit) const;

    [[nodiscard]] bool isLit(const LightmapImage& image, u32 point) const
    {
        return image.states[points[point].pixel] == TexelState::Lit;
    }
};

template <typename Function>
void LightmapFilter::Impl::forEachPoint(Function&& function) const
{
    const auto work = [&](u32 firstCell, u32 lastCell, u32)
    {
        std::vector<u32> around;
        for (u32 c = firstCell; c < lastCell; ++c)
        {
            const Cell& cell = cells[c];
            around.clear();
            for (i32 x = -1; x <= 1; ++x)
            {
                for (i32 y = -1; y <= 1; ++y)
                {
                    // The three along z are one after the other.
                    const std::array<i32, 3> first{cell.at[0] + x, cell.at[1] + y, cell.at[2] - 1};
                    auto found = std::ranges::lower_bound(cells, first, {}, &Cell::at);
                    for (; found != cells.end() && found->at[0] == first[0] && found->at[1] == first[1] &&
                           found->at[2] <= cell.at[2] + 1;
                         ++found)
                    {
                        for (u32 i = 0; i < found->count; ++i)
                        {
                            around.push_back(found->first + i);
                        }
                    }
                }
            }
            for (u32 i = 0; i < cell.count; ++i)
            {
                function(cell.first + i, std::span<const u32>(around));
            }
        }
    };
    const auto count = static_cast<u32>(cells.size());
    if (jobs != nullptr)
    {
        jobs->parallelFor(count, 16, work);
    }
    else
    {
        work(0, count, 0);
    }
}

template <typename Visit>
void LightmapFilter::Impl::forEachNeighbor(u32 point, std::span<const u32> around, f32 reach,
                                           Visit&& visit) const
{
    const Point& center = points[point];
    const f32 farthest = reach * texelSize * reach * texelSize;
    for (const u32 index : around)
    {
        const Point& other = points[index];
        const Vec3 way = other.position - center.position;
        const f32 distanceSquared = glm::dot(way, way);
        if (distanceSquared >= farthest || index == point ||
            glm::dot(center.geometric, other.geometric) < kSameSide ||
            std::abs(glm::dot(way, center.geometric)) > kPlaneDistance ||
            std::abs(glm::dot(way, other.geometric)) > kPlaneDistance)
        {
            continue;
        }
        visit(index, distanceSquared);
    }
}

LightmapFilter::LightmapFilter(const LightmapSize& size, std::span<const LightmapTexel> texels, f32 texelSize,
                               JobSystem* jobs)
    : m_impl(std::make_unique<Impl>())
{
    KAY_PROFILE_ZONE("Sort lightmap texels");
    KAY_ASSERT_MSG(texelSize > 0.0f, "LightmapFilter: a texel has a side of {} m", texelSize);
    Impl& impl = *m_impl;
    impl.texelSize = texelSize;
    impl.jobs = jobs;
    const f32 cellSize = kReach * texelSize;
    std::vector<std::pair<std::array<i32, 3>, u32>> order;
    order.reserve(texels.size());
    for (usize i = 0; i < texels.size(); ++i)
    {
        const Vec3 cell = glm::floor(texels[i].position / cellSize);
        order.push_back({{static_cast<i32>(cell.x), static_cast<i32>(cell.y), static_cast<i32>(cell.z)},
                         static_cast<u32>(i)});
    }
    std::ranges::sort(order);
    impl.points.reserve(texels.size());
    for (const auto& [at, index] : order)
    {
        if (impl.cells.empty() || impl.cells.back().at != at)
        {
            impl.cells.push_back({at, static_cast<u32>(impl.points.size()), 0});
        }
        ++impl.cells.back().count;
        const LightmapTexel& texel = texels[index];
        Point& point = impl.points.emplace_back();
        point.position = texel.position;
        point.coverage = texel.coveredFraction();
        point.normal = unpackNormal(texel.normal);
        point.geometric = unpackNormal(texel.geometricNormal);
        point.pixel = u32{texel.y} * size.width + texel.x;
        point.node = texel.node;
    }
}

LightmapFilter::~LightmapFilter() = default;
LightmapFilter::LightmapFilter(LightmapFilter&& other) noexcept = default;
LightmapFilter& LightmapFilter::operator=(LightmapFilter&& other) noexcept = default;

void LightmapFilter::spreadFireflies(LightmapImage& image) const
{
    KAY_PROFILE_ZONE("Spread fireflies");
    const Impl& impl = *m_impl;
    // What each firefly gives to each of its neighbors; black for the others.
    std::vector<Vec3> gifts(impl.points.size(), Vec3(0.0f));
    std::vector<f32> excess(impl.points.size(), 0.0f); // the part of its light that goes, from 0 to 1
    impl.forEachPoint(
        [&](u32 point, std::span<const u32> around)
        {
            const Vec3& light = image.light[impl.points[point].pixel];
            const f32 own = luminance(light);
            if (!impl.isLit(image, point) || own <= 0.0f)
            {
                return;
            }
            // Among few neighbors, as on the edge of a board, it looks farther.
            std::array<f32, kFireflyRank> brightest{};
            u32 count = 0;
            for (const f32 reach : {kFireflyReach, kReach})
            {
                brightest.fill(0.0f);
                count = 0;
                impl.forEachNeighbor(point, around, reach,
                                     [&](u32 other, f32)
                                     {
                                         if (!impl.isLit(image, other))
                                         {
                                             return;
                                         }
                                         ++count;
                                         f32 value = luminance(image.light[impl.points[other].pixel]);
                                         for (f32& bright : brightest)
                                         {
                                             if (value > bright)
                                             {
                                                 std::swap(value, bright);
                                             }
                                         }
                                     });
                if (count > kFireflyRank)
                {
                    break;
                }
            }
            const f32 most = brightest.back() * kFireflyFactor;
            if (count <= kFireflyRank || own <= most)
            {
                return;
            }
            u32 takers = 0;
            impl.forEachNeighbor(point, around, kReach,
                                 [&](u32 other, f32) { takers += impl.isLit(image, other) ? 1u : 0u; });
            excess[point] = 1.0f - most / own;
            gifts[point] = light * (excess[point] / static_cast<f32>(takers));
        });

    const std::vector<Vec3> directions = image.direction;
    impl.forEachPoint(
        [&](u32 point, std::span<const u32> around)
        {
            if (!impl.isLit(image, point))
            {
                return;
            }
            const u32 pixel = impl.points[point].pixel;
            Vec3 light = image.light[pixel] * (1.0f - excess[point]);
            f32 weight = luminance(light);
            Vec3 direction = directions[pixel] * weight;
            impl.forEachNeighbor(point, around, kReach,
                                 [&](u32 other, f32)
                                 {
                                     if (excess[other] > 0.0f)
                                     {
                                         const f32 added = luminance(gifts[other]);
                                         light += gifts[other];
                                         direction += directions[impl.points[other].pixel] * added;
                                         weight += added;
                                     }
                                 });
            image.light[pixel] = light;
            if (weight > 0.0f)
            {
                image.direction[pixel] = direction / weight;
            }
        });
}

void LightmapFilter::smooth(LightmapImage& image) const
{
    KAY_PROFILE_ZONE("Smooth lightmap");
    const Impl& impl = *m_impl;
    // Every round averages the same lights, those of the network, and compares those of the round before.
    const std::vector<Vec3> lights = image.light;
    const std::vector<Vec3> directions = image.direction;
    std::vector<f32> compared(impl.points.size());
    for (const Round& round : kRounds)
    {
        for (usize i = 0; i < impl.points.size(); ++i)
        {
            compared[i] = logLight(image.light[impl.points[i].pixel]);
        }
        impl.forEachPoint(
            [&](u32 point, std::span<const u32> around)
            {
                if (!impl.isLit(image, point))
                {
                    return;
                }
                const Point& center = impl.points[point];
                f32 weights = areaOf(center);
                Vec3 light = lights[center.pixel] * weights;
                f32 brightness = luminance(light);
                Vec3 direction = directions[center.pixel] * brightness;
                impl.forEachNeighbor(point, around, round.reach,
                                     [&](u32 index, f32 distanceSquared)
                                     {
                                         const f32 difference =
                                             std::abs(compared[index] - compared[point]) / round.difference;
                                         if (difference > kMostDifference || !impl.isLit(image, index))
                                         {
                                             return;
                                         }
                                         const Point& other = impl.points[index];
                                         // The cosine to the eighth: a curved surface mixes only with what is
                                         // nearly flat.
                                         f32 turned = std::max(glm::dot(center.normal, other.normal), 0.0f);
                                         turned *= turned;
                                         turned *= turned;
                                         turned *= turned;
                                         const f32 weight =
                                             falloff(distanceSquared, round.reach * impl.texelSize) * turned *
                                             areaOf(other) * std::exp(-difference * difference);
                                         const Vec3 added = lights[other.pixel] * weight;
                                         const f32 addedBrightness = luminance(added);
                                         light += added;
                                         direction += directions[other.pixel] * addedBrightness;
                                         weights += weight;
                                         brightness += addedBrightness;
                                     });
                image.light[center.pixel] = light / weights;
                if (brightness > 0.0f)
                {
                    image.direction[center.pixel] = direction / brightness;
                }
            });
    }
}

void LightmapFilter::lightDarkCharts(LightmapImage& image) const
{
    KAY_PROFILE_ZONE("Light dark charts");
    const Impl& impl = *m_impl;
    const LightmapCharts charts = findCharts(image);
    std::vector<bool> hasLight(charts.count, false);
    for (usize i = 0; i < image.states.size(); ++i)
    {
        if (image.states[i] == TexelState::Lit)
        {
            hasLight[charts.texels[i]] = true;
        }
    }
    std::vector<u8> found(impl.points.size(), 0); // not bool: two threads can write two that are side by side
    impl.forEachPoint(
        [&](u32 point, std::span<const u32> around)
        {
            const u32 pixel = impl.points[point].pixel;
            if (hasLight[charts.texels[pixel]])
            {
                return;
            }
            f32 weights = 0.0f;
            Vec3 light(0.0f);
            Vec3 direction(0.0f);
            impl.forEachNeighbor(
                point, around, kDarkReach,
                [&](u32 index, f32 distanceSquared)
                {
                    if (!impl.isLit(image, index) || impl.points[index].node != impl.points[point].node)
                    {
                        return;
                    }
                    const Point& other = impl.points[index];
                    const f32 weight = falloff(distanceSquared, kDarkReach * impl.texelSize) * areaOf(other);
                    light += image.light[other.pixel] * weight;
                    direction += image.direction[other.pixel] * weight;
                    weights += weight;
                });
            if (weights > 0.0f)
            {
                image.light[pixel] = light / weights;
                image.direction[pixel] = direction / weights;
                found[point] = 1;
            }
        });
    for (usize i = 0; i < impl.points.size(); ++i)
    {
        if (found[i] != 0)
        {
            image.states[impl.points[i].pixel] = TexelState::Lit;
        }
    }
}

} // namespace kay::bake
