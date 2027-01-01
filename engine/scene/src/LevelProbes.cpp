// SPDX-License-Identifier: MIT
#include "kay/scene/LevelProbes.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "kay/core/Log.h"
#include "kay/scene/Level.h"

namespace kay::scene
{
namespace
{

using assets::LightProbe;
using assets::LightProbeGrid;

// LightProbeGrid::range, in steps: nothing farther than one step asks a probe for its light, and a little
// more keeps a wall flat between one direction and the next.
constexpr f32 kRangeSteps = 2.0f;
// Over how many meters, past the surface that a probe sees, what it gives goes away: less than a wall is
// thick, and enough that a step of whoever walks does not show it.
constexpr f32 kSurfaceFade = 0.1f;
// What a probe behind a wall counts for. Not 0, so that something in a place that no probe sees has the light
// of those nearby.
constexpr f32 kHiddenWeight = 0.001f;

// The grid over a box, with a probe every `spacing` meters or a little less. Its `first` is not set, and its
// count is 0 when it has too many.
[[nodiscard]] LightProbeGrid gridOver(const math::Vec3& min, const math::Vec3& max, f32 spacing)
{
    LightProbeGrid grid;
    grid.min = min;
    grid.max = max;
    f32 count = 1.0f;
    for (int axis = 0; axis < 3; ++axis)
    {
        // A side of 4.0001 m, from the digits of a file, is a side of 4.
        const f32 side = std::max(1.0f, std::ceil((max[axis] - min[axis]) / spacing - 0.01f));
        count *= side;
        grid.counts[static_cast<usize>(axis)] =
            static_cast<u32>(std::min(side, static_cast<f32>(assets::kMaxLightProbes)));
    }
    if (!(count <= static_cast<f32>(assets::kMaxLightProbes)))
    {
        grid.counts = {};
        return grid;
    }
    const math::Vec3 step = grid.step();
    grid.range = kRangeSteps * std::max({step.x, step.y, step.z});
    return grid;
}

} // namespace

std::optional<std::vector<LightProbeGrid>> probeGrids(const Level& level, const math::Aabb& bounds)
{
    std::vector<LightProbeGrid> grids;
    const f32 spacing = level.probes.spacing;
    for (const LevelCell& cell : level.cells)
    {
        grids.push_back(gridOver(cell.min, cell.max, cell.probeSpacing > 0.0f ? cell.probeSpacing : spacing));
    }
    if (grids.empty() && !bounds.isEmpty())
    {
        // At least a step on each side: a level can be only a floor.
        const math::Vec3 half = glm::max(bounds.max - bounds.min, math::Vec3(spacing)) * 0.5f;
        grids.push_back(gridOver(bounds.center() - half, bounds.center() + half, spacing));
    }
    u64 count = 0;
    for (LightProbeGrid& grid : grids)
    {
        grid.first = static_cast<u32>(count);
        count += grid.count() > 0 ? grid.count() : assets::kMaxLightProbes + 1u;
        if (count > assets::kMaxLightProbes)
        {
            logError("A light probe every {} m makes more than {} of them: raise the spacing of the level",
                     spacing, assets::kMaxLightProbes);
            return std::nullopt;
        }
    }
    return grids;
}

f32 probeVisibility(const LightProbe& probe, f32 range, const math::Vec3& toPoint)
{
    const math::Vec3 size = glm::abs(toPoint);
    const int axis = size.x >= size.y && size.x >= size.z ? 0 : (size.y >= size.z ? 1 : 2);
    const f32 distance = size[axis];
    if (!(distance > 0.0f))
    {
        return 1.0f;
    }
    // The way goes through a face of the cube that the directions make, between four of them. Over that
    // face, the inverse of the distance of a flat surface is linear: mixing it gives the surface back.
    const int first = (axis + 1) % 3;
    const int second = (axis + 2) % 3;
    const auto signOf = [&toPoint](int which)
    {
        return toPoint[which] < 0.0f ? -1 : 1;
    };
    const f32 alongFirst = size[first] / distance;
    const f32 alongSecond = size[second] / distance;
    f32 inverse = 0.0f;
    for (int corner = 0; corner < 4; ++corner)
    {
        const bool isFirst = (corner & 1) != 0;
        const bool isSecond = (corner & 2) != 0;
        std::array<int, 3> direction{};
        direction[static_cast<usize>(axis)] = signOf(axis);
        direction[static_cast<usize>(first)] = isFirst ? signOf(first) : 0;
        direction[static_cast<usize>(second)] = isSecond ? signOf(second) : 0;
        const f32 stored = static_cast<f32>(
            probe.distances[assets::probeDirection(direction[0], direction[1], direction[2])]);
        inverse += (isFirst ? alongFirst : 1.0f - alongFirst) *
                   (isSecond ? alongSecond : 1.0f - alongSecond) / std::max(stored, 1.0f);
    }
    const f32 surface = range / 255.0f / inverse;
    return std::clamp(1.0f - (distance - surface) / kSurfaceFade, 0.0f, 1.0f);
}

std::optional<math::SphericalHarmonics> probeLight(const assets::LightProbes& probes, const math::Vec3& point)
{
    math::SphericalHarmonics light;
    f32 total = 0.0f;
    for (const LightProbeGrid& grid : probes.grids)
    {
        const math::Vec3 step = grid.step();
        // From 0, half a step outside the box, to 1, half a step inside: through a door the light goes from
        // that of a grid to that of the next one.
        const math::Vec3 inside = glm::clamp(glm::min(point - grid.min, grid.max - point) / step + 0.5f,
                                             math::Vec3(0.0f), math::Vec3(1.0f));
        const f32 fade = inside.x * inside.y * inside.z;
        if (!(fade > 0.0f))
        {
            continue;
        }
        const math::Vec3 last(static_cast<f32>(grid.counts[0] - 1), static_cast<f32>(grid.counts[1] - 1),
                              static_cast<f32>(grid.counts[2] - 1));
        const math::Vec3 place =
            glm::clamp((point - grid.min) / step - 0.5f, math::Vec3(0.0f), last); // in probes
        const math::Vec3 before = glm::floor(place);
        const math::Vec3 past = place - before;
        for (u32 corner = 0; corner < 8; ++corner)
        {
            std::array<u32, 3> at{};
            f32 weight = fade;
            for (int axis = 0; axis < 3; ++axis)
            {
                const u32 isNext = (corner >> axis) & 1u;
                at[static_cast<usize>(axis)] = static_cast<u32>(before[axis]) + isNext;
                weight *= isNext != 0 ? past[axis] : 1.0f - past[axis];
            }
            if (!(weight > 0.0f))
            {
                continue; // past the last one too
            }
            const LightProbe& probe =
                probes.probes[grid.first + at[0] + grid.counts[0] * (at[1] + grid.counts[1] * at[2])];
            if (probe.isInside != 0)
            {
                continue;
            }
            weight *=
                std::max(probeVisibility(probe, grid.range, point - grid.positionOf(at[0], at[1], at[2])),
                         kHiddenWeight);
            math::SphericalHarmonics part = probe.illuminance();
            part *= weight;
            light += part;
            total += weight;
        }
    }
    if (!(total > 0.0f))
    {
        return std::nullopt;
    }
    light *= 1.0f / total;
    return light;
}

} // namespace kay::scene
