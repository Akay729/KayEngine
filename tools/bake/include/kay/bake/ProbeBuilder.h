// SPDX-License-Identifier: MIT
#pragma once

// From the samples of the path tracer to the light probes of a level.

#include <span>
#include <vector>

#include "kay/assets/LightProbes.h"
#include "kay/bake/PathTracer.h"

namespace kay::bake
{

// Where the probes of the grids are, in the order of assets::LightProbes: for PathTracer::beginProbes.
[[nodiscard]] std::vector<ProbePoint> probePoints(std::span<const assets::LightProbeGrid> grids);

// The probes of the grids, from the light of each point of probePoints. Those that are inside something have
// no light. The others lose most of their noise: each takes a part of the light of those beside it that it
// sees, without what comes straight from the lamps, which has none. That changes nothing where the light
// grows evenly from one probe to the next, and it does not go through walls.
[[nodiscard]] assets::LightProbes buildLightProbes(std::span<const assets::LightProbeGrid> grids,
                                                   std::span<const ProbeLight> light);

} // namespace kay::bake
