// SPDX-License-Identifier: MIT
#pragma once

// The reflection probes of a level (assets::ReflectionProbes): where kay-bake draws them from, and what takes
// its reflections from each.

#include <optional>
#include <vector>

#include "kay/assets/ReflectionProbes.h"
#include "kay/math/Bounds.h"

namespace kay::assets
{
struct LightProbes;
} // namespace kay::assets

namespace kay::scene
{

struct Level;

// The probes of `level`, without their images (ReflectionProbe::image and luminance): those of its nodes that
// stay still, in their order, and then one for each cell, or a single one over `bounds`, those of what stays
// still, when it has no cells (LevelReflections::perCell). The one of a cell looks from its middle or, when
// there are `lightProbes`, from the nearest to it that is not inside something. nullopt, after logging it,
// when they are more than assets::kMaxReflectionProbes.
[[nodiscard]] std::optional<std::vector<assets::ReflectionProbe>>
reflectionPlaces(const Level& level, const math::Aabb& bounds, const assets::LightProbes& lightProbes);

} // namespace kay::scene
