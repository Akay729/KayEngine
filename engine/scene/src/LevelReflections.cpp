// SPDX-License-Identifier: MIT
#include "kay/scene/LevelReflections.h"

#include <limits>
#include <unordered_map>

#include "kay/assets/LightProbes.h"
#include "kay/core/Log.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace kay::scene
{

using assets::LightProbeGrid;
using assets::ReflectionProbe;

namespace
{

// How far outside its box the one of a cell goes away: about the width of a doorway's frame, so that the next
// room takes over while one goes through.
constexpr f32 kCellFade = 0.5f;
// The smallest half side of a box: a level can be only a floor.
constexpr f32 kMinHalfSize = 0.5f;

// Of the light probes in the box that are not inside something, the nearest to its center: it knows that
// nothing is there. The center itself without them.
[[nodiscard]] math::Vec3 freePoint(const math::Vec3& center, const math::Vec3& halfSize,
                                   const assets::LightProbes& lightProbes)
{
    f32 nearest = std::numeric_limits<f32>::infinity();
    math::Vec3 result = center;
    for (const LightProbeGrid& grid : lightProbes.grids)
    {
        if (glm::any(glm::greaterThan(glm::abs(grid.min + grid.max - 2.0f * center),
                                      halfSize * 2.0f + grid.max - grid.min)))
        {
            continue; // elsewhere
        }
        u32 index = grid.first;
        for (u32 z = 0; z < grid.counts[2]; ++z)
        {
            for (u32 y = 0; y < grid.counts[1]; ++y)
            {
                for (u32 x = 0; x < grid.counts[0]; ++x, ++index)
                {
                    const math::Vec3 position = grid.positionOf(x, y, z);
                    const f32 distance = glm::distance(position, center);
                    if (distance < nearest && lightProbes.probes[index].isInside == 0 &&
                        glm::all(glm::lessThanEqual(glm::abs(position - center), halfSize)))
                    {
                        nearest = distance;
                        result = position;
                    }
                }
            }
        }
    }
    return result;
}

[[nodiscard]] ReflectionProbe probeOver(const math::Vec3& min, const math::Vec3& max, u32 side,
                                        const assets::LightProbes& lightProbes)
{
    ReflectionProbe probe;
    probe.center = (min + max) * 0.5f;
    probe.halfSize = glm::max((max - min) * 0.5f, math::Vec3(kMinHalfSize));
    probe.position = freePoint(probe.center, probe.halfSize, lightProbes);
    probe.fade = kCellFade;
    probe.side = side;
    return probe;
}

[[nodiscard]] ReflectionProbe probeOf(const LevelReflection& source, const math::Mat4& world, u32 side)
{
    const math::Pose pose = math::poseFromMatrix(world);
    ReflectionProbe probe;
    probe.center = pose.position;
    probe.halfSize = glm::max(glm::abs(source.size * pose.scale) * 0.5f, math::Vec3(0.001f));
    probe.rotation = pose.rotation;
    probe.position = math::Vec3(pose.matrix() * math::Vec4(source.offset, 1.0f));
    probe.fade = source.fade;
    probe.side = source.side != 0 ? source.side : side;
    return probe;
}

} // namespace

std::optional<std::vector<ReflectionProbe>> reflectionPlaces(const Level& level, const math::Aabb& bounds,
                                                             const assets::LightProbes& lightProbes)
{
    std::vector<ReflectionProbe> probes;
    const std::vector<bool> isStill = stillNodes(level);
    std::unordered_map<u32, math::Mat4> worlds; // of the nodes before, by id
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        const LevelNode& node = level.nodes[i];
        math::Mat4 world = node.pose().matrix();
        if (node.parent != 0)
        {
            world = worlds.at(node.parent) * world;
        }
        worlds.emplace(node.id, world);
        if (!node.reflection)
        {
            continue;
        }
        if (!isStill[i])
        {
            logWarn("The reflection probe of '{}' is left out: its node can be moved", node.name);
            continue;
        }
        probes.push_back(probeOf(*node.reflection, world, level.reflections.side));
    }
    if (level.reflections.perCell)
    {
        for (const LevelCell& cell : level.cells)
        {
            probes.push_back(probeOver(cell.min, cell.max, level.reflections.side, lightProbes));
        }
        if (level.cells.empty() && !bounds.isEmpty())
        {
            probes.push_back(probeOver(bounds.min, bounds.max, level.reflections.side, lightProbes));
        }
    }
    if (probes.size() > assets::kMaxReflectionProbes)
    {
        logError("The level asks for {} reflection probes: {} at most", probes.size(),
                 assets::kMaxReflectionProbes);
        return std::nullopt;
    }
    return probes;
}

} // namespace kay::scene
