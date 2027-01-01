// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <functional>

#include "kay/assets/LightProbes.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

namespace kay::tests
{

// The same illuminance, in lux, whichever way a surface faces.
[[nodiscard]] inline math::SphericalHarmonics uniformLight(const math::Vec3& illuminance)
{
    math::SphericalHarmonics light;
    light.coefficients[0] = illuminance / math::harmonicsAt(math::Vec3(0.0f, 0.0f, 1.0f))[0];
    return light;
}

// Probes that have nothing around them, in one grid of `counts` over `bounds`: each has the light that
// `illuminance` gives for its place, the same from every side.
[[nodiscard]] inline assets::LightProbes
openProbes(const math::Aabb& bounds, const std::array<u32, 3>& counts,
           const std::function<math::Vec3(const math::Vec3& point)>& illuminance)
{
    assets::LightProbes probes;
    assets::LightProbeGrid& grid = probes.grids.emplace_back();
    grid.min = bounds.min;
    grid.max = bounds.max;
    grid.counts = counts;
    grid.range = 1.0f;
    for (u32 z = 0; z < counts[2]; ++z)
    {
        for (u32 y = 0; y < counts[1]; ++y)
        {
            for (u32 x = 0; x < counts[0]; ++x)
            {
                assets::LightProbe& probe = probes.probes.emplace_back();
                probe.setIlluminance(uniformLight(illuminance(grid.positionOf(x, y, z))));
                probe.distances.fill(255); // farther than the range
            }
        }
    }
    return probes;
}

} // namespace kay::tests
