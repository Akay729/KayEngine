// SPDX-License-Identifier: MIT
// kay::scene::reflectionPlaces: the reflection probes that a level asks for, and where they look from.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelReflections.h"

using kay::f32;
using kay::u32;
using kay::assets::LightProbes;
using kay::assets::ReflectionProbe;
using kay::math::Vec3;
using kay::scene::Level;
using kay::scene::LevelCell;
using kay::scene::LevelNode;
using kay::scene::LevelReflection;
using kay::scene::reflectionPlaces;
using kay::tests::ExpectedErrors;

namespace
{

[[nodiscard]] LevelCell cellOf(std::string name, const Vec3& min, const Vec3& max)
{
    LevelCell cell;
    cell.name = std::move(name);
    cell.min = min;
    cell.max = max;
    return cell;
}

[[nodiscard]] LevelNode nodeOf(u32 id, u32 parent, const Vec3& position)
{
    LevelNode node;
    node.id = id;
    node.parent = parent;
    node.position = position;
    return node;
}

} // namespace

TEST_CASE("scene::reflectionPlaces: one for each cell, which looks from where there is room")
{
    Level level;
    level.reflections.side = 256;
    level.cells = {cellOf("a", {0.0f, 0.0f, 0.0f}, {4.0f, 3.0f, 4.0f}),
                   cellOf("b", {4.0f, 0.0f, 0.0f}, {8.0f, 3.0f, 2.0f})};
    LightProbes lights;
    lights.grids.push_back({{0.0f, 0.0f, 0.0f}, {4.0f, 3.0f, 4.0f}, {5, 1, 1}, 0, 1.0f});
    lights.probes.resize(5);
    lights.probes[2].isInside = 1; // the one in the middle

    auto places = reflectionPlaces(level, {Vec3(-50.0f), Vec3(50.0f)}, lights);
    REQUIRE(places.has_value());
    REQUIRE(places->size() == 2);
    const ReflectionProbe& first = (*places)[0];
    CHECK((first.center == Vec3(2.0f, 1.5f, 2.0f)));
    CHECK((first.halfSize == Vec3(2.0f, 1.5f, 2.0f)));
    CHECK(glm::distance(first.position, Vec3(1.2f, 1.5f, 2.0f)) < 1e-5f);
    CHECK(first.side == 256);
    CHECK(first.fade > 0.0f);
    CHECK(((*places)[1].position == Vec3(6.0f, 1.5f, 1.0f))); // no light probes: its middle

    level.reflections.perCell = false;
    places = reflectionPlaces(level, {Vec3(-50.0f), Vec3(50.0f)}, lights);
    REQUIRE(places.has_value());
    CHECK(places->empty());
}

TEST_CASE("scene::reflectionPlaces: a level without cells has one over what it is made of")
{
    const Level level;
    auto places = reflectionPlaces(level, {Vec3(-3.0f, 0.0f, -1.0f), Vec3(3.0f, 0.0f, 5.0f)}, {});
    REQUIRE(places.has_value());
    REQUIRE(places->size() == 1);
    CHECK((places->front().center == Vec3(0.0f, 0.0f, 2.0f)));
    CHECK(places->front().halfSize.y > 0.0f); // only a floor: a box all the same
    places = reflectionPlaces(level, {}, {});
    REQUIRE(places.has_value());
    CHECK(places->empty());
}

TEST_CASE("scene::reflectionPlaces: those of the nodes come first, turned and scaled as their nodes are")
{
    Level level;
    level.nodes = {nodeOf(1, 0, {10.0f, 0.0f, 0.0f}), nodeOf(2, 1, {0.0f, 1.0f, -2.0f}), nodeOf(3, 0, {})};
    level.nodes[0].rotation = glm::angleAxis(kay::math::kPi / 2.0f, Vec3(0.0f, 1.0f, 0.0f)); // -Z goes to -X
    level.nodes[1].scale = Vec3(2.0f, 1.0f, 1.0f);
    level.nodes[1].reflection = LevelReflection{{3.0f, 2.0f, 4.0f}, {0.0f, 0.5f, 1.0f}, 0.25f, 128};
    level.nodes[2].reflection.emplace();
    level.nodes[2].mass = 1.0f; // it can be moved: the picture would stay behind

    std::optional<std::vector<ReflectionProbe>> places;
    {
        const ExpectedErrors expectedErrors;
        places = reflectionPlaces(level, {Vec3(-1.0f), Vec3(1.0f)}, {});
    }
    REQUIRE(places.has_value());
    REQUIRE(places->size() == 2);
    const ReflectionProbe& probe = places->front();
    CHECK(glm::distance(probe.center, Vec3(8.0f, 1.0f, 0.0f)) < 1e-5f);
    CHECK(glm::distance(probe.halfSize, Vec3(3.0f, 1.0f, 2.0f)) < 1e-5f);
    CHECK(glm::distance(probe.position, Vec3(9.0f, 1.5f, 0.0f)) < 1e-5f);
    CHECK(glm::distance(probe.rotation * Vec3(0.0f, 0.0f, -1.0f), Vec3(-1.0f, 0.0f, 0.0f)) < 1e-5f);
    CHECK(probe.fade == doctest::Approx(0.25f));
    CHECK(probe.side == 128);
    CHECK((places->back().center == Vec3(0.0f)));
}

TEST_CASE("scene::reflectionPlaces: too many are refused")
{
    Level level;
    for (u32 i = 0; i <= kay::assets::kMaxReflectionProbes; ++i)
    {
        level.cells.push_back(cellOf(std::to_string(i), Vec3(0.0f), Vec3(1.0f)));
    }
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(reflectionPlaces(level, {}, {}).has_value());
}
