// SPDX-License-Identifier: MIT
#pragma once

// The light probes of a level (assets::LightProbes): where kay-bake puts them, and the light they give to
// something that moves among them.

#include <optional>
#include <vector>

#include "kay/assets/LightProbes.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

namespace kay::scene
{

struct Level;

// The grids for the probes of `level`: one for each cell, or a single one over `bounds`, those of what stays
// still, when it has no cells. nullopt, after logging it, when they are more than assets::kMaxLightProbes.
[[nodiscard]] std::optional<std::vector<assets::LightProbeGrid>> probeGrids(const Level& level,
                                                                            const math::Aabb& bounds);

// The illuminance, in lux, of a small thing at `point` on the side that faces each direction: a mix of the
// probes around it, which changes smoothly as it moves, from one cell to another too. Those inside something
// do not count, and those behind a wall do so little that they only matter when there is no other. nullopt
// where there is none.
[[nodiscard]] std::optional<math::SphericalHarmonics> probeLight(const assets::LightProbes& probes,
                                                                 const math::Vec3& point);

// How much the light of `probe`, of a grid with this LightProbeGrid::range, counts `toPoint` away from it: 1
// when nothing is in between, 0 behind a surface.
[[nodiscard]] f32 probeVisibility(const assets::LightProbe& probe, f32 range, const math::Vec3& toPoint);

} // namespace kay::scene
