// SPDX-License-Identifier: MIT
// scene::lightmapNodes and addLightmapNeeds: what of a level has a lightmap, and how fine.
#include <map>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace
{

using kay::f32;
using kay::Guid;
using kay::u32;
using kay::math::Vec3;
using kay::scene::addLightmapNeeds;
using kay::scene::Level;
using kay::scene::LevelNode;
using kay::scene::LightmapNeed;
using kay::scene::lightmapNodes;

const Guid kWall = kay::derivedGuid({}, "test", "wall");
const Guid kBox = kay::derivedGuid({}, "test", "box");

LevelNode& addNode(Level& level, const Guid& mesh, u32 parent = 0)
{
    LevelNode node;
    node.id = static_cast<u32>(level.nodes.size()) + 1;
    node.parent = parent;
    node.mesh = mesh;
    level.nodes.push_back(node);
    return level.nodes.back();
}

} // namespace

TEST_CASE("scene::lightmapNodes: the meshes that stay where they are, unless the level says no")
{
    Level level;
    addNode(level, kWall);
    addNode(level, {});                          // a group
    addNode(level, kBox, 2);                     // in the group
    addNode(level, kBox).mass = 2.0f;            // can be pushed
    addNode(level, kBox, 4);                     // goes with it
    addNode(level, kBox, 5);                     // and so does what is on that
    addNode(level, kBox).lightmapDensity = 0.0f; // excluded
    addNode(level, kBox, 7);                     // what is on it is not
    CHECK((lightmapNodes(level) == std::vector<bool>{true, false, true, false, false, false, false, true}));
    CHECK(lightmapNodes({}).empty());
}

TEST_CASE("scene::addLightmapNeeds: the finest that the nodes of a mesh ask for")
{
    Level level;
    level.lightmaps.texelsPerMeter = 16.0f;
    addNode(level, kWall).scale = {4.0f, 2.0f, 1.0f}; // the largest axis counts
    addNode(level, kBox);
    addNode(level, kBox).lightmapDensity = 2.0f;
    addNode(level, {}).scale = Vec3(3.0f);
    addNode(level, kBox, 4).lightmapDensity = 0.5f; // less than the one before
    addNode(level, kBox).mass = 1.0f;
    level.nodes.back().scale = Vec3(100.0f); // moves: it does not count
    std::map<Guid, LightmapNeed> needs;
    addLightmapNeeds(level, needs);
    REQUIRE(needs.size() == 2);
    CHECK((needs.at(kWall) == LightmapNeed{64.0f, 2048}));
    CHECK((needs.at(kBox) == LightmapNeed{32.0f, 2048}));

    // To turn a thing, or to move it, does not ask for another layout.
    level.nodes[0].rotation = glm::angleAxis(0.7f, glm::normalize(Vec3(1.0f, 2.0f, 3.0f)));
    level.nodes[0].position = {1.0f, 2.0f, 3.0f};
    std::map<Guid, LightmapNeed> turned;
    addLightmapNeeds(level, turned);
    CHECK((turned == needs));

    // Another level with the same meshes: the finest density, and the smallest pages.
    Level other;
    other.lightmaps.texelsPerMeter = 40.0f;
    other.lightmaps.pageSide = 1024;
    addNode(other, kBox);
    addLightmapNeeds(other, needs);
    CHECK((needs.at(kWall) == LightmapNeed{64.0f, 2048}));
    CHECK((needs.at(kBox) == LightmapNeed{40.0f, 1024}));

    // Nothing that is squeezed flat to a point.
    Level flat;
    addNode(flat, kWall).scale = Vec3(0.0f);
    std::map<Guid, LightmapNeed> none;
    addLightmapNeeds(flat, none);
    CHECK(none.empty());
}
