// SPDX-License-Identifier: MIT
#include "kay/bake/ProbeBuilder.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>

#include "kay/bake/LightmapImage.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/scene/LevelProbes.h"

namespace kay::bake
{
namespace
{

// Calls `visit` with the place of each probe of a grid, in order.
template <typename Visit>
void forEachProbe(const assets::LightProbeGrid& grid, const Visit& visit)
{
    for (u32 z = 0; z < grid.counts[2]; ++z)
    {
        for (u32 y = 0; y < grid.counts[1]; ++y)
        {
            for (u32 x = 0; x < grid.counts[0]; ++x)
            {
                visit(std::array<u32, 3>{x, y, z});
            }
        }
    }
}

// A grid whose probes have their light, but for what PathTracer has found for each: `probes` and `light` are
// those of this grid only.
struct Grid
{
    const assets::LightProbeGrid& grid;
    std::span<const assets::LightProbe> probes;
    std::span<const ProbeLight> light;

    // nullopt outside the grid, and for a probe inside something.
    [[nodiscard]] std::optional<usize> find(const std::array<u32, 3>& at,
                                            const std::array<int, 3>& away) const
    {
        std::array<u32, 3> place{};
        for (usize axis = 0; axis < 3; ++axis)
        {
            const i64 moved = i64{at[axis]} + away[axis];
            if (moved < 0 || moved >= i64{grid.counts[axis]})
            {
                return std::nullopt;
            }
            place[axis] = static_cast<u32>(moved);
        }
        const usize index = place[0] + usize{grid.counts[0]} * (place[1] + usize{grid.counts[1]} * place[2]);
        return probes[index].isInside == 0 ? std::optional(index) : std::nullopt;
    }

    // How well two probes, `way` from each other, see each other.
    [[nodiscard]] f32 sight(usize from, usize to, const math::Vec3& way) const
    {
        return std::min(scene::probeVisibility(probes[from], grid.range, way),
                        scene::probeVisibility(probes[to], grid.range, -way));
    }

    // The light of the probe at `at` that does not come straight from a lamp, mixed with that of those
    // around it: a kernel of 1, 2, 1 along each axis.
    [[nodiscard]] math::SphericalHarmonics smoothed(const std::array<u32, 3>& at) const;
};

math::SphericalHarmonics Grid::smoothed(const std::array<u32, 3>& at) const
{
    const usize center = *find(at, {});
    const math::Vec3 step = grid.step();
    math::SphericalHarmonics sum = light[center].indirect;
    f32 total = 1.0f;
    // Half of the directions, each with the opposite one: two probes on the two sides of this one, as far as
    // each other, leave in its place a light that grows evenly. One without the other would move it.
    for (usize number = assets::kProbeDirectionCount / 2 + 1; number < assets::kProbeDirectionCount; ++number)
    {
        const auto digits = static_cast<int>(number);
        const std::array<int, 3> away = {digits % 3 - 1, digits / 3 % 3 - 1, digits / 9 - 1};
        const std::optional<usize> after = find(at, away);
        const std::optional<usize> before = find(at, {-away[0], -away[1], -away[2]});
        if (!after || !before)
        {
            continue;
        }
        const math::Vec3 way = step * math::Vec3(static_cast<f32>(away[0]), static_cast<f32>(away[1]),
                                                 static_cast<f32>(away[2]));
        f32 weight = std::min(sight(center, *after, way), sight(center, *before, -way));
        for (const int along : away)
        {
            weight *= along != 0 ? 0.5f : 1.0f;
        }
        math::SphericalHarmonics pair = light[*after].indirect;
        pair += light[*before].indirect;
        pair *= weight;
        sum += pair;
        total += 2.0f * weight;
    }
    sum *= 1.0f / total;
    return sum;
}

} // namespace

std::vector<ProbePoint> probePoints(std::span<const assets::LightProbeGrid> grids)
{
    std::vector<ProbePoint> points;
    for (const assets::LightProbeGrid& grid : grids)
    {
        forEachProbe(grid, [&](const std::array<u32, 3>& at)
                     { points.push_back({grid.positionOf(at[0], at[1], at[2]), grid.range}); });
    }
    return points;
}

assets::LightProbes buildLightProbes(std::span<const assets::LightProbeGrid> grids,
                                     std::span<const ProbeLight> light)
{
    KAY_PROFILE_ZONE("Build light probes");
    assets::LightProbes result;
    result.grids.assign(grids.begin(), grids.end());
    result.probes.resize(light.size());
    for (usize i = 0; i < light.size(); ++i)
    {
        result.probes[i].distances = light[i].distances;
        result.probes[i].isInside = light[i].insideFraction > kHiddenFraction ? 1 : 0;
    }
    KAY_ASSERT_MSG(assets::findProblem(result).empty(), "buildLightProbes: the light is not of these grids");
    for (const assets::LightProbeGrid& range : grids)
    {
        const Grid grid{
            range, std::span<const assets::LightProbe>(result.probes).subspan(range.first, range.count()),
            light.subspan(range.first, range.count())};
        usize index = range.first;
        forEachProbe(range,
                     [&](const std::array<u32, 3>& at)
                     {
                         assets::LightProbe& probe = result.probes[index];
                         if (probe.isInside == 0)
                         {
                             math::SphericalHarmonics illuminance = grid.smoothed(at);
                             illuminance += light[index].direct;
                             probe.setIlluminance(illuminance);
                         }
                         ++index;
                     });
    }
    return result;
}

} // namespace kay::bake
