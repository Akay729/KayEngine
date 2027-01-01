// SPDX-License-Identifier: MIT
// bake::buildLightProbes: the noise of the probes goes, and their light stays where it is.
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/LightProbes.h"
#include "kay/bake/PathTracer.h"
#include "kay/bake/ProbeBuilder.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::LightProbeGrid;
using kay::assets::LightProbes;
using kay::assets::probeDirection;
using kay::bake::buildLightProbes;
using kay::bake::ProbeLight;
using kay::bake::ProbePoint;
using kay::bake::probePoints;
using kay::math::Vec3;

// Two grids side by side, with a probe every half a meter.
[[nodiscard]] std::vector<LightProbeGrid> testGrids()
{
    return {{{0.0f, 0.0f, 0.0f}, {4.0f, 3.0f, 5.0f}, {8, 6, 10}, 0, 1.0f},
            {{4.0f, 0.0f, 0.0f}, {5.0f, 1.0f, 1.0f}, {2, 2, 2}, 480, 1.0f}};
}

// Probes that see nothing around them, with the light that `light` says for each point.
template <typename Light>
[[nodiscard]] std::vector<ProbeLight> lightOf(const std::vector<ProbePoint>& points, const Light& light)
{
    std::vector<ProbeLight> result;
    for (const ProbePoint& point : points)
    {
        ProbeLight& probe = result.emplace_back();
        probe.distances.fill(255);
        probe.indirect.coefficients[0] = Vec3(light(point.position));
    }
    return result;
}

[[nodiscard]] f32 lightOf(const LightProbes& probes, usize index)
{
    return probes.probes[index].illuminance().coefficients[0].x;
}

} // namespace

TEST_CASE("bake::buildLightProbes: a light that grows evenly stays as it is, up to the edge")
{
    const std::vector<LightProbeGrid> grids = testGrids();
    const std::vector<ProbePoint> points = probePoints(grids);
    REQUIRE(points.size() == 488);
    CHECK((points[1].position == Vec3(0.75f, 0.25f, 0.25f)));
    CHECK((points[480].position == Vec3(4.25f, 0.25f, 0.25f)));
    const auto even = [](const Vec3& point)
    {
        return 20.0f + 3.0f * point.x - 2.0f * point.y + point.z;
    };
    std::vector<ProbeLight> light = lightOf(points, even);
    light[100].direct.coefficients[3] = Vec3(7.0f); // only its own
    const LightProbes probes = buildLightProbes(grids, light);
    CHECK((probes.grids == grids));
    REQUIRE(probes.probes.size() == points.size());
    f32 worst = 0.0f;
    for (usize i = 0; i < points.size(); ++i)
    {
        worst = std::max(worst, std::abs(lightOf(probes, i) / even(points[i].position) - 1.0f));
    }
    CHECK(worst < 0.001f); // the digits of a half
    CHECK(probes.probes[100].illuminance().coefficients[3].x == 7.0f);
    CHECK(probes.probes[101].illuminance().coefficients[3].x == 0.0f);
}

TEST_CASE("bake::buildLightProbes: most of the noise goes")
{
    const std::vector<LightProbeGrid> grids = testGrids();
    std::mt19937 random(7);
    std::normal_distribution<f32> noise(0.0f, 10.0f);
    const LightProbes probes = buildLightProbes(
        grids, lightOf(probePoints(grids), [&](const Vec3&) { return 100.0f + noise(random); }));
    f64 inside = 0.0;
    u32 count = 0;
    for (u32 i = 0; i < grids[0].count(); ++i)
    {
        const u32 x = i % 8;
        const u32 y = i / 8 % 6;
        const u32 z = i / 48;
        if (x > 0 && x < 7 && y > 0 && y < 5 && z > 0 && z < 9)
        {
            inside += std::pow(f64{lightOf(probes, i)} - 100.0, 2.0);
            ++count;
        }
    }
    CHECK(std::sqrt(inside / count) < 3.0); // of 10
}

TEST_CASE("bake::buildLightProbes: the light does not go through a wall nor out of what is solid")
{
    const std::vector<LightProbeGrid> grids = testGrids();
    const std::vector<ProbePoint> points = probePoints(grids);
    // A wall at x = 2, and something around the point (0.75, 0.75, 0.75).
    std::vector<ProbeLight> light =
        lightOf(points, [](const Vec3& point) { return point.x < 2.0f ? 1000.0f : 1.0f; });
    usize solid = 0;
    for (usize i = 0; i < points.size(); ++i)
    {
        for (int y = -1; y <= 1; ++y)
        {
            for (int z = -1; z <= 1; ++z)
            {
                const f32 distance = std::min(std::abs(points[i].position.x - 2.0f), 1.0f);
                light[i].distances[probeDirection(points[i].position.x < 2.0f ? 1 : -1, y, z)] =
                    static_cast<u8>(std::lround(255.0f * distance));
            }
        }
        if (points[i].position == Vec3(0.75f))
        {
            solid = i;
            light[i].insideFraction = 0.9f;
            light[i].indirect.coefficients[0] = Vec3(1e4f);
        }
    }
    const LightProbes probes = buildLightProbes(grids, light);
    CHECK(probes.probes[solid].isInside == 1);
    CHECK(lightOf(probes, solid) == 0.0f);
    for (usize i = 0; i < points.size(); ++i)
    {
        if (i != solid)
        {
            CAPTURE(points[i].position.x);
            CHECK(probes.probes[i].isInside == 0);
            CHECK(lightOf(probes, i) ==
                  doctest::Approx(points[i].position.x < 2.0f ? 1000.0f : 1.0f).epsilon(0.01));
        }
    }
}
