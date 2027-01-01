// SPDX-License-Identifier: MIT
#include "kay/scene/LevelLightmaps.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "kay/math/Math.h"
#include "kay/scene/Level.h"

namespace kay::scene
{
namespace
{

// `value` to a part in a thousand: the last digits of the scale change when something is only turned, and
// each change asks for a new layout.
[[nodiscard]] f32 rounded(f32 value)
{
    constexpr f32 kSteps = 1024.0f;
    int exponent = 0;
    const f32 fraction = std::frexp(value, &exponent);
    return std::ldexp(std::round(fraction * kSteps) / kSteps, exponent);
}

} // namespace

std::vector<bool> stillNodes(const Level& level)
{
    std::vector<bool> result;
    result.reserve(level.nodes.size());
    std::unordered_map<u32, bool> moves; // of the nodes before, by id
    for (const LevelNode& node : level.nodes)
    {
        const bool isMovable = node.mass > 0.0f || (node.parent != 0 && moves.at(node.parent));
        moves.emplace(node.id, isMovable);
        result.push_back(!isMovable);
    }
    return result;
}

std::vector<bool> lightmapNodes(const Level& level)
{
    std::vector<bool> result = stillNodes(level);
    for (usize i = 0; i < result.size(); ++i)
    {
        const LevelNode& node = level.nodes[i];
        result[i] = result[i] && node.mesh.isValid() && node.lightmapDensity > 0.0f;
    }
    return result;
}

void addLightmapNeeds(const Level& level, std::map<Guid, LightmapNeed>& needs)
{
    const std::vector<bool> lit = lightmapNodes(level);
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
        if (!lit[i])
        {
            continue;
        }
        const math::Mat3 axes(world);
        const f32 scale = std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])});
        const f32 texelsPerUnit = rounded(level.lightmaps.texelsPerMeter * node.lightmapDensity * scale);
        if (!(texelsPerUnit > 0.0f))
        {
            continue; // squeezed into nothing
        }
        LightmapNeed& need =
            needs.try_emplace(node.mesh, LightmapNeed{0.0f, level.lightmaps.pageSide}).first->second;
        need.texelsPerUnit = std::max(need.texelsPerUnit, texelsPerUnit);
        need.maxSide = std::min(need.maxSide, level.lightmaps.pageSide);
    }
}

} // namespace kay::scene
