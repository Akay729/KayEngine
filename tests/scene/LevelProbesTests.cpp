// SPDX-License-Identifier: MIT
// scene::probeGrids and probeLight: where the light probes of a level are, and what something among them
// gets.
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/LightProbes.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelProbes.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::LightProbe;
using kay::assets::LightProbeGrid;
using kay::assets::LightProbes;
using kay::math::Aabb;
using kay::math::SphericalHarmonics;
using kay::math::Vec3;
using kay::scene::Level;
using kay::scene::LevelCell;
using kay::scene::probeGrids;
using kay::scene::probeLight;

// The same light from everywhere, `value` of it.
[[nodiscard]] SphericalHarmonics uniform(f32 value)
{
    SphericalHarmonics light;
    light.coefficients[0] = Vec3(value);
    return light;
}

// What a test knows of a place.
struct Place
{
    std::function<f32(const Vec3& point)> light;
    // How far the surfaces are from a point in a direction, in lengths of that direction.
    std::function<f32(const Vec3& point, const Vec3& direction)> surface = [](const Vec3&, const Vec3&)
    {
        return std::numeric_limits<f32>::infinity();
    };
    std::function<bool(const Vec3& point)> isInside = [](const Vec3&)
    {
        return false;
    };
};

[[nodiscard]] LightProbes probesOf(const Level& level, const Place& place, const Aabb& bounds = {})
{
    LightProbes probes;
    std::optional<std::vector<LightProbeGrid>> grids = probeGrids(level, bounds);
    REQUIRE(grids.has_value());
    probes.grids = *grids;
    for (const LightProbeGrid& grid : probes.grids)
    {
        REQUIRE(grid.first == probes.probes.size());
        for (u32 i = 0; i < grid.count(); ++i)
        {
            const Vec3 point = grid.positionOf(i % grid.counts[0], i / grid.counts[0] % grid.counts[1],
                                               i / (grid.counts[0] * grid.counts[1]));
            LightProbe& probe = probes.probes.emplace_back();
            probe.isInside = place.isInside(point) ? 1 : 0;
            // What is inside something must not be seen: a light that would show.
            probe.setIlluminance(uniform(probe.isInside != 0 ? 1e4f : place.light(point)));
            for (int z = -1; z <= 1; ++z)
            {
                for (int y = -1; y <= 1; ++y)
                {
                    for (int x = -1; x <= 1; ++x)
                    {
                        const Vec3 direction(static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(z));
                        const f32 distance = std::min(place.surface(point, direction) / grid.range, 1.0f);
                        probe.distances[kay::assets::probeDirection(x, y, z)] =
                            static_cast<u8>(std::lround(255.0f * distance));
                    }
                }
            }
        }
    }
    REQUIRE(kay::assets::findProblem(probes).empty());
    return probes;
}

// The light of a point, on one side: they are all the same here. -1: none.
[[nodiscard]] f32 lightAt(const LightProbes& probes, const Vec3& point)
{
    const std::optional<SphericalHarmonics> light = probeLight(probes, point);
    return light ? light->coefficients[0].x : -1.0f;
}

[[nodiscard]] LevelCell cellOf(const char* name, const Vec3& min, const Vec3& max, f32 spacing = 0.0f)
{
    LevelCell cell;
    cell.name = name;
    cell.min = min;
    cell.max = max;
    cell.probeSpacing = spacing;
    return cell;
}

// The plane x = `where`, seen from both of its sides.
[[nodiscard]] std::function<f32(const Vec3&, const Vec3&)> wallAt(f32 where)
{
    return [where](const Vec3& point, const Vec3& direction)
    {
        const f32 distance = (where - point.x) / direction.x;
        return distance > 0.0f ? distance : std::numeric_limits<f32>::infinity();
    };
}

} // namespace

TEST_CASE("scene::probeGrids: a grid for each cell, with its own spacing if it has one")
{
    Level level;
    level.cells = {cellOf("a", {0.0f, 0.0f, 0.0f}, {4.0f, 3.0f, 2.2f}),
                   cellOf("b", {4.0f, 0.0f, 0.0f}, {5.0f, 3.0f, 1.0f}, 0.25f)};
    const auto grids = probeGrids(level, {Vec3(-50.0f), Vec3(50.0f)});
    REQUIRE(grids.has_value());
    REQUIRE(grids->size() == 2);
    const LightProbeGrid& first = (*grids)[0];
    CHECK((first.counts == std::array<u32, 3>{8, 6, 5}));
    CHECK(first.first == 0);
    CHECK(first.range == doctest::Approx(1.0f));
    CHECK((first.positionOf(0, 0, 0) == Vec3(0.25f, 0.25f, 0.22f))); // on no side of the box
    CHECK(first.positionOf(7, 5, 4).z == doctest::Approx(1.98f));
    const LightProbeGrid& second = (*grids)[1];
    CHECK((second.counts == std::array<u32, 3>{4, 12, 4}));
    CHECK(second.first == 240);
    CHECK(second.range == doctest::Approx(0.5f));
}

TEST_CASE("scene::probeGrids: a level without cells has one over what it is made of")
{
    Level level;
    level.probes.spacing = 1.0f;
    auto grids = probeGrids(level, {Vec3(-3.0f, 0.0f, 0.0f), Vec3(3.0f, 0.0f, 10.00001f)});
    REQUIRE(grids.has_value());
    REQUIRE(grids->size() == 1);
    CHECK((grids->front().counts == std::array<u32, 3>{6, 1, 10})); // only a floor: as thick as a step
    CHECK(grids->front().min.y == doctest::Approx(-0.5f));
    grids = probeGrids(level, {});
    REQUIRE(grids.has_value());
    CHECK(grids->empty());

    const kay::tests::ExpectedErrors expectedErrors;
    CHECK_FALSE(probeGrids(level, {Vec3(0.0f), Vec3(200.0f)}).has_value());
    CHECK_FALSE(probeGrids(level, {Vec3(0.0f), Vec3(1e30f)}).has_value());
    level.cells = {cellOf("a", Vec3(0.0f), Vec3(100.0f)), cellOf("b", Vec3(200.0f), Vec3(300.0f))};
    CHECK_FALSE(probeGrids(level, {}).has_value()); // each of them alone would do
}

TEST_CASE("scene::probeLight: between the probes the light changes as they do, and stops at the edge")
{
    Level level;
    level.cells = {cellOf("a", Vec3(0.0f), {4.0f, 3.0f, 5.0f})};
    Place place;
    place.light = [](const Vec3& point)
    {
        return 10.0f + 2.0f * point.x - point.y + 3.0f * point.z;
    };
    const LightProbes probes = probesOf(level, place);
    for (const Vec3& point :
         {Vec3(0.25f, 0.25f, 0.25f), Vec3(1.1f, 2.3f, 4.6f), Vec3(2.0f, 1.0f, 3.33f), Vec3(3.7f, 0.3f, 0.9f)})
    {
        CAPTURE(point.x);
        CHECK(lightAt(probes, point) == doctest::Approx(place.light(point)).epsilon(0.002));
    }
    // Nearer to a side than the last probe, or a little outside: as the last one.
    CHECK(lightAt(probes, {0.0f, 1.0f, 1.0f}) ==
          doctest::Approx(place.light({0.25f, 1.0f, 1.0f})).epsilon(0.002));
    CHECK(lightAt(probes, {-0.2f, 1.0f, 1.0f}) ==
          doctest::Approx(place.light({0.25f, 1.0f, 1.0f})).epsilon(0.002));
    CHECK(lightAt(probes, {-0.3f, 1.0f, 1.0f}) == -1.0f);
    CHECK_FALSE(probeLight({}, Vec3(1.0f)).has_value());
}

TEST_CASE("scene::probeLight: what is inside something does not count, and elsewhere the others do")
{
    Level level;
    level.cells = {cellOf("a", Vec3(0.0f), Vec3(4.0f))};
    Place place;
    place.light = [](const Vec3&)
    {
        return 5.0f;
    };
    place.isInside = [](const Vec3& point)
    {
        return point.y < 1.0f;
    };
    const LightProbes probes = probesOf(level, place);
    CHECK(lightAt(probes, {2.0f, 2.0f, 2.0f}) == doctest::Approx(5.0f));
    CHECK(lightAt(probes, {2.0f, 0.8f, 2.0f}) == doctest::Approx(5.0f));
    CHECK(lightAt(probes, {2.0f, 0.4f, 2.0f}) == -1.0f);
}

TEST_CASE("scene::probeLight: the light does not go through a wall")
{
    // A room cut in two by a wall at x = 2.1, between two probes: bright on one side, dark on the other. The
    // wall is 20 cm thick: no probe is in it, as with a wall thinner than a step.
    Level level;
    level.cells = {cellOf("a", Vec3(0.0f), {4.0f, 3.0f, 4.0f})};
    Place place;
    place.light = [](const Vec3& point)
    {
        return point.x < 2.0f ? 100.0f : 1.0f;
    };
    place.surface = [](const Vec3& point, const Vec3& direction)
    {
        return std::min(wallAt(1.9f)(point, direction), wallAt(2.1f)(point, direction));
    };
    const LightProbes probes = probesOf(level, place);
    for (const f32 y : {0.1f, 1.37f, 2.0f})
    {
        for (const f32 z : {0.4f, 2.0f, 3.1f})
        {
            CAPTURE(y);
            CAPTURE(z);
            // Also right against it.
            for (const f32 x : {1.3f, 1.7f, 1.88f})
            {
                CAPTURE(x);
                CHECK(lightAt(probes, {x, y, z}) == doctest::Approx(100.0f).epsilon(0.02));
            }
            for (const f32 x : {2.12f, 2.3f, 2.7f})
            {
                CAPTURE(x);
                CHECK(lightAt(probes, {x, y, z}) == doctest::Approx(1.0f).epsilon(0.25));
            }
        }
    }
    // Without what the probes know of the surfaces, it would.
    place.surface = Place{}.surface;
    CHECK(lightAt(probesOf(level, place), {2.12f, 1.37f, 2.0f}) > 20.0f);
}

TEST_CASE("scene::probeLight: a place that no probe sees has the light of those nearby")
{
    Level level;
    level.cells = {cellOf("a", Vec3(0.0f), Vec3(2.0f))};
    Place place;
    place.light = [](const Vec3& point)
    {
        return 1.0f + point.x;
    };
    place.surface = [](const Vec3&, const Vec3&)
    {
        return 0.01f;
    }; // every one in a box of its own
    const LightProbes probes = probesOf(level, place);
    CHECK(lightAt(probes, {1.0f, 1.0f, 1.0f}) == doctest::Approx(2.0f).epsilon(0.01));
}

TEST_CASE("scene::probeLight: through a door the light goes smoothly from a room to the next")
{
    // Two rooms that touch, the second with a finer grid: in front of the door nothing hides it.
    Level level;
    level.cells = {cellOf("bright", {0.0f, 0.0f, 0.0f}, {4.0f, 3.0f, 4.0f}),
                   cellOf("dark", {4.1f, 0.0f, 0.0f}, {8.0f, 3.0f, 4.0f}, 0.3f)};
    Place place;
    place.light = [](const Vec3& point)
    {
        return point.x < 4.0f ? 100.0f : 0.0f;
    };
    const LightProbes probes = probesOf(level, place);
    f32 before = lightAt(probes, {3.0f, 1.0f, 2.0f});
    CHECK(before == doctest::Approx(100.0f));
    f32 largest = 0.0f;
    for (f32 x = 3.0f; x < 5.0f; x += 0.01f)
    {
        const f32 light = lightAt(probes, {x, 1.0f, 2.0f});
        REQUIRE(light >= 0.0f);
        largest = std::max(largest, std::abs(light - before));
        before = light;
    }
    CHECK(before == doctest::Approx(0.0f));
    CHECK(largest < 8.0f); // of 100, for a centimeter
}
