// SPDX-License-Identifier: MIT
#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/CVar.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/import/CookedWriter.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::Guid;
using kay::u32;
using kay::usize;
using kay::assets::CookedScene;
using kay::assets::kNoIndex;
using kay::assets::LightType;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::scene::buildLevel;
using kay::scene::Entity;
using kay::scene::findProblem;
using kay::scene::Level;
using kay::scene::levelFromText;
using kay::scene::LevelNode;
using kay::scene::LevelReflection;
using kay::scene::levelToText;
using kay::scene::LightSource;
using kay::scene::MeshInstance;
using kay::scene::readCookedLevel;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::scene::WorldTransform;
using kay::tests::ExpectedErrors;

const Guid kRoomModel = kay::derivedGuid({}, "test", "room");
const Guid kLampModel = kay::derivedGuid({}, "test", "lamp");

// A model as kay-cook gives it: two meshes, "<name>-0" and "<name>-1", with a material for each, and an image
// that the second material reads.
[[nodiscard]] CookedScene testModel(const Guid& guid, const std::string& name)
{
    CookedScene model;
    for (u32 i = 0; i < 2; ++i)
    {
        kay::assets::SceneMesh& mesh = model.asset.meshes.emplace_back();
        mesh.name = name + "-" + std::to_string(i);
        mesh.bounds.min = Vec3(-1.0f);
        mesh.bounds.max = Vec3(1.0f);
        kay::assets::MeshPart& part = mesh.parts.emplace_back();
        part.material = i;
        model.asset.materials.emplace_back().name = mesh.name;
    }
    model.asset.materials[1].baseColorTexture = 0;
    model.asset.images.emplace_back().name = name;
    model.images.push_back(kay::derivedGuid(guid, "image", name));
    model.meshes = kay::assets::cookedMeshGuids(guid, model.asset.meshes);
    return model;
}

[[nodiscard]] std::vector<CookedScene> testModels()
{
    std::vector<CookedScene> models;
    models.push_back(testModel(kRoomModel, "room"));
    models.push_back(testModel(kLampModel, "lamp"));
    return models;
}

// Two rooms with a door, a table with a lamp on it, a place to start and two settings: something of all that
// a level can have.
[[nodiscard]] Level testLevel()
{
    Level level;
    level.models = {{kRoomModel, "scenes/room.glb"}, {kLampModel, "scenes/lamp.glb"}};

    LevelNode table;
    table.id = 1;
    table.name = "Table";
    table.position = {1.0f, 0.1f, -2.0f};
    table.rotation = glm::angleAxis(0.7f, Vec3(0.0f, 1.0f, 0.0f));
    table.scale = {1.0f, 2.0f, 1.0f};
    table.mesh = testModel(kRoomModel, "room").meshes[1];
    table.mass = 12.5f;
    LevelNode lamp;
    lamp.id = 7; // ids are not positions
    lamp.parent = 1;
    lamp.name = "Lamp \"blue\"";
    lamp.position = {0.0f, 0.75f, 0.0f};
    lamp.mesh = testModel(kLampModel, "lamp").meshes[0];
    lamp.lightmapDensity = 0.5f;
    lamp.bakeEmission = false;
    lamp.light.emplace();
    lamp.light->type = LightType::Spot;
    lamp.light->color = {0.2f, 0.4f, 1.0f};
    lamp.light->intensity = 120.0f;
    lamp.light->range = 6.0f;
    lamp.light->innerConeAngle = 0.3f;
    lamp.light->outerConeAngle = 0.6f;
    lamp.light->castsShadow = true;
    lamp.light->bakeMode = kay::assets::BakeMode::Baked;
    LevelNode start;
    start.id = 3;
    start.name = "Start";
    start.start = true;
    start.reflection = LevelReflection{{6.0f, 2.5f, 3.0f}, {0.0f, 1.0f, 0.5f}, 0.25f, 256};
    level.nodes = {table, lamp, start};

    level.cells = {{"kitchen", Vec3(-2.0f), Vec3(2.0f), {}},
                   {"hall",
                    {2.0f, -2.0f, -2.0f},
                    Vec3(6.0f, 2.0f, 2.0f),
                    {Vec4(1.0f, 0.0f, 0.0f, -2.0f), Vec4(-1.0f, 0.0f, 0.0f, 6.0f),
                     Vec4(0.0f, 1.0f, 0.0f, 2.0f), Vec4(0.0f, -0.6f, 0.8f, 2.0f)}}};
    level.portals = {{"door",
                      "kitchen",
                      "hall",
                      {{2.0f, -2.0f, -0.5f}, {2.0f, 0.0f, -0.5f}, {2.0f, 0.0f, 0.5f}, {2.0f, -2.0f, 0.5f}}}};
    level.settings = {{"r.exposure.ev100", "4.5"}, {"r.bloom", "off"}};
    level.lightmaps.texelsPerMeter = 32.0f;
    level.lightmaps.pageSide = 1024;
    level.reflections = {false, 256};
    return level;
}

[[nodiscard]] std::string textOf(const Level& level)
{
    const std::optional<std::string> text = levelToText(level);
    REQUIRE(text.has_value());
    return *text;
}

} // namespace

TEST_CASE("scene::levelToText: a level is read back as it was, and written with the same text")
{
    const Level level = testLevel();
    const std::string text = textOf(level);

    const std::optional<Level> read = levelFromText(text, "test");
    REQUIRE(read.has_value());
    CHECK((*read == level));
    CHECK(textOf(*read) == text);

    // An empty one is a level too.
    const std::string empty = textOf({});
    const std::optional<Level> readEmpty = levelFromText(empty, "test");
    REQUIRE(readEmpty.has_value());
    CHECK((*readEmpty == Level{}));
}

TEST_CASE("scene::levelToText: what a node does not have is not in the file")
{
    Level level;
    LevelNode node;
    node.id = 4;
    node.name = "Empty";
    level.nodes.push_back(node);
    const std::string text = textOf(level);
    CHECK(text.find("\"$type\": \"scene.Level\"") != std::string::npos);
    CHECK(text.find("\"Empty\"") != std::string::npos);
    for (const std::string_view field :
         {"parent", "position", "rotation", "scale", "mesh", "light", "mass", "start", "lightmapDensity",
          "bakeEmission", "lightmaps", "reflection", "reflections"})
    {
        CAPTURE(field);
        CHECK(text.find('"' + std::string(field) + '"') == std::string::npos);
    }
}

TEST_CASE("scene::findProblem: what makes a level unusable")
{
    Level level = testLevel();
    CHECK(findProblem(level).empty());
    std::string expected;

    SUBCASE("a model without a guid")
    {
        level.models[0].guid = {};
        expected = "scenes/room.glb";
    }
    SUBCASE("a model that is there twice")
    {
        level.models[1].guid = level.models[0].guid;
        expected = "scenes/lamp.glb";
    }
    SUBCASE("a node without an id")
    {
        level.nodes[2].id = 0;
        expected = "id";
    }
    SUBCASE("two nodes with the same id")
    {
        level.nodes[2].id = 1;
        expected = "same id";
    }
    SUBCASE("a parent after its child")
    {
        std::swap(level.nodes[0], level.nodes[1]);
        expected = "parent";
    }
    SUBCASE("a node that is its own parent")
    {
        level.nodes[0].parent = 1;
        expected = "parent";
    }
    SUBCASE("a rotation that is not one")
    {
        level.nodes[0].rotation = {2.0f, 0.0f, 0.0f, 0.0f};
        expected = "rotation";
    }
    SUBCASE("a light whose cones are the wrong way round")
    {
        level.nodes[1].light->innerConeAngle = 0.7f;
        expected = "light";
    }
    SUBCASE("a reflection probe that looks from outside its box")
    {
        level.nodes[2].reflection->offset.y = 1.5f;
        expected = "reflection";
    }
    SUBCASE("a reflection probe with a box of no size")
    {
        level.nodes[2].reflection->size.z = 0.0f;
        level.nodes[2].reflection->offset.z = 0.0f;
        expected = "size";
    }
    SUBCASE("a side that no reflection probe has")
    {
        level.reflections.side = 300;
        expected = "side";
    }
    SUBCASE("a negative mass")
    {
        level.nodes[0].mass = -1.0f;
        expected = "mass";
    }
    SUBCASE("lightmaps without texels")
    {
        level.lightmaps.texelsPerMeter = 0.0f;
        expected = "texelsPerMeter";
    }
    SUBCASE("a side that the textures of the lightmaps cannot have")
    {
        level.lightmaps.pageSide = 1000;
        expected = "pageSide";
    }
    SUBCASE("a node with a negative density")
    {
        level.nodes[1].lightmapDensity = -1.0f;
        expected = "lightmapDensity";
    }
    SUBCASE("a cell whose name has a dot")
    {
        level.cells[1].name = "hall.2";
        expected = "dots";
    }
    SUBCASE("two cells with the same name")
    {
        level.cells[1].name = "kitchen";
        expected = "same name";
    }
    SUBCASE("a cell with nothing inside")
    {
        level.cells[0].max.y = level.cells[0].min.y;
        expected = "empty";
    }
    SUBCASE("a cell with too few planes")
    {
        level.cells[1].planes.pop_back();
        expected = "3 planes";
    }
    SUBCASE("a plane whose normal is not of unit length")
    {
        level.cells[1].planes[0].x = 3.0f;
        expected = "normal";
    }
    SUBCASE("a portal to a cell that is not there")
    {
        level.portals[0].to = "cellar";
        expected = "cellar";
    }
    SUBCASE("a portal from a cell to itself")
    {
        level.portals[0].to = "kitchen";
        expected = "itself";
    }
    SUBCASE("a portal without an area")
    {
        level.portals[0].corners.resize(2);
        expected = "corners";
    }

    const std::string problem = findProblem(level);
    CAPTURE(problem);
    CHECK(problem.find(expected) != std::string::npos);
    // Nobody writes it, and nobody reads it.
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(levelToText(level).has_value());
    const std::vector<std::byte> cooked = kay::import::writeCookedLevel(level, {});
    CHECK_FALSE(readCookedLevel(cooked, "test").has_value());
}

TEST_CASE("scene::levelFromText: a text that is not a level")
{
    const std::string text = textOf(testLevel());
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(levelFromText("", "test").has_value());
    CHECK_FALSE(levelFromText("[]", "test").has_value());
    CHECK_FALSE(levelFromText("{}", "test").has_value()); // it does not say what it is
    CHECK_FALSE(levelFromText(text.substr(0, text.size() / 2), "test").has_value());

    const auto replaced = [&text](std::string_view from, std::string_view to)
    {
        std::string changed = text;
        const usize at = changed.find(from);
        REQUIRE(at != std::string::npos);
        return changed.replace(at, from.size(), to);
    };
    CHECK_FALSE(levelFromText(replaced("\"id\": 7", "\"id\": \"seven\""), "test").has_value());
    CHECK_FALSE(levelFromText(replaced("\"id\": 7", "\"id\": 1"), "test").has_value());
    CHECK_FALSE(levelFromText(replaced("\"$version\": 1", "\"$version\": 99"), "test").has_value());
}

TEST_CASE("scene::readCookedLevel: the cooked level is the one of the source")
{
    const Level level = testLevel();
    const std::vector<std::byte> file = kay::import::writeCookedLevel(level, {});
    const std::optional<Level> read = readCookedLevel(file, "test");
    REQUIRE(read.has_value());
    CHECK((*read == level));
    // The same level always gives the same file.
    CHECK(kay::import::writeCookedLevel(*read, {}) == file);

    const ExpectedErrors expectedErrors;
    for (const usize size : {usize{0}, usize{20}, file.size() / 2, file.size() - 1})
    {
        CAPTURE(size);
        CHECK_FALSE(readCookedLevel(std::span(file).first(size), "test").has_value());
    }
    std::vector<std::byte> damaged = file;
    damaged[file.size() / 2] ^= std::byte{1};
    CHECK_FALSE(readCookedLevel(damaged, "test").has_value());
}

TEST_CASE("scene::buildLevel: the models one after the other, and a node for each of the level")
{
    const Level level = testLevel();
    const std::optional<CookedScene> built = buildLevel(level, testModels(), "test");
    REQUIRE(built.has_value());

    REQUIRE(built->asset.meshes.size() == 4);
    CHECK(built->asset.meshes[1].name == "room-1");
    CHECK(built->asset.meshes[2].name == "lamp-0");
    REQUIRE(built->asset.materials.size() == 4);
    CHECK(built->firstMaterials == std::vector<u32>{0, 0, 2, 2});
    for (u32 i = 0; i < 4; ++i)
    {
        CAPTURE(i);
        CHECK(built->asset.meshes[i].parts[0].material == i);
        CHECK(built->asset.materials[i].name == built->asset.meshes[i].name);
    }
    REQUIRE(built->asset.images.size() == 2);
    CHECK(built->images.size() == 2);
    CHECK(built->asset.materials[0].baseColorTexture == kNoIndex);
    CHECK(built->asset.materials[1].baseColorTexture == 0);
    CHECK(built->asset.materials[3].baseColorTexture == 1);

    REQUIRE(built->asset.nodes.size() == 3);
    const kay::assets::Node& table = built->asset.nodes[0];
    CHECK(table.name == "Table");
    CHECK(table.mesh == 1);
    CHECK(table.parent == kNoIndex);
    CHECK(table.light == kNoIndex);
    CHECK(table.mass == 12.5f);
    const kay::assets::Node& lamp = built->asset.nodes[1];
    CHECK(lamp.parent == 0);
    CHECK(lamp.mesh == 2);
    REQUIRE(lamp.light == 0);
    CHECK(built->asset.lights[0].name == lamp.name);
    CHECK(built->asset.lights[0].intensity == 120.0f);
    CHECK(built->asset.lights[0].castsShadow);
    CHECK((built->asset.lights[0].bakeMode == kay::assets::BakeMode::Baked));
    // On the table, which is twice as high: 0.1 + 2 x 0.75.
    CHECK(lamp.worldTransform[12] == doctest::Approx(1.0f));
    CHECK(lamp.worldTransform[13] == doctest::Approx(1.6f));
    CHECK(lamp.worldTransform[14] == doctest::Approx(-2.0f));
    CHECK(lamp.localTransform[13] == 0.75f);
    CHECK(built->asset.nodes[2].mesh == kNoIndex);
    // Their lightmaps go by the numbers of the nodes in the level, all the way to the entities.
    Scene scene;
    const std::vector<Entity> entities = scene.addAsset(built->asset);
    for (usize i = 0; i < built->asset.nodes.size(); ++i)
    {
        CAPTURE(i);
        CHECK(built->asset.nodes[i].lightmap == level.nodes[i].id);
        const MeshInstance* const instance = scene.world().get<MeshInstance>(entities[i]);
        CHECK((instance == nullptr ? 0 : instance->lightmap()) ==
              (built->asset.nodes[i].mesh == kNoIndex ? 0 : level.nodes[i].id));
    }

    REQUIRE(built->asset.cells.size() == 2);
    CHECK(built->asset.cells[0].planes.size() == 6);
    CHECK(built->asset.cells[1].planes.size() == 4);
    for (const kay::math::Plane& plane : built->asset.cells[0].planes)
    {
        // Two metres from the centre of the kitchen, which is inside.
        CHECK(plane.offset == 2.0f);
    }
    REQUIRE(built->asset.portals.size() == 1);
    CHECK((built->asset.portals[0].cells == std::array<u32, 2>{0, 1}));
    CHECK(built->asset.portals[0].corners.size() == 4);
}

TEST_CASE("scene::buildLevel: a mesh that the models do not have")
{
    Level level = testLevel();
    level.nodes[1].mesh = kay::derivedGuid({}, "test", "another");
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(buildLevel(level, testModels(), "test").has_value());
}

TEST_CASE("scene::buildLevel: two scenes of the same level do not touch each other")
{
    const std::optional<CookedScene> built = buildLevel(testLevel(), testModels(), "test");
    REQUIRE(built.has_value());
    Scene kept;
    const std::vector<Entity> keptEntities = kept.addAsset(built->asset);
    kept.updateTransforms();
    {
        Scene played;
        const std::vector<Entity> entities = played.addAsset(built->asset);
        REQUIRE(entities.size() == keptEntities.size());
        played.world().get<Transform>(entities[0])->set(glm::translate(kay::math::Mat4(1.0f), Vec3(9.0f)));
        played.world().get<LightSource>(entities[1])->light.intensity = 1.0f;
        played.world().destroy(entities[2]);
        played.updateTransforms();
        CHECK(played.world().get<WorldTransform>(entities[0])->matrix()[3].x == 9.0f);

        CHECK(kept.world().isAlive(keptEntities[2]));
        CHECK(kept.world().get<LightSource>(keptEntities[1])->light.intensity == 120.0f);
        kept.updateTransforms();
        CHECK(kept.world().get<WorldTransform>(keptEntities[0])->matrix()[3].x == 1.0f);
    }
    // And one outlives the other.
    CHECK(kept.cells().cells().size() == 2);
    CHECK(kept.world().get<MeshInstance>(keptEntities[1])->mesh() == 2);
}

TEST_CASE("scene::applySettings: the variables of a level, when nobody has chosen otherwise")
{
    f32 exposure = 0.0f;
    bool bloom = true;
    bool vsync = true;
    u32 samples = 4;
    kay::CVarRegistry variables;
    variables.addReal({"r.exposure.ev100", "The exposure"}, exposure, -6.0f, 20.0f);
    variables.addBool({"r.bloom", "The bloom"}, bloom);
    variables.addBool({"r.vsync", "Up to the user", kay::CVarFlags::Saved}, vsync);
    variables.addInt({"r.samples", "The samples"}, samples, 1, 8);

    Level level;
    level.settings = {{"r.exposure.ev100", "4.5"}, {"r.bloom", "off"}};
    SUBCASE("all at their defaults")
    {
        CHECK(kay::scene::applySettings(level, variables) == 2);
        CHECK(exposure == 4.5f);
        CHECK_FALSE(bloom);
    }
    SUBCASE("one that was chosen on the command line")
    {
        REQUIRE(variables.setFromText("r.exposure.ev100", "2").succeeded);
        CHECK(kay::scene::applySettings(level, variables) == 1);
        CHECK(exposure == 2.0f);
        CHECK_FALSE(bloom);
    }
    SUBCASE("those that a level cannot set")
    {
        level.settings = {{"r.vsync", "off"}, {"r.nothing", "1"}, {"r.samples", "many"}, {"r.bloom", "off"}};
        const ExpectedErrors expectedErrors;
        CHECK(kay::scene::applySettings(level, variables) == 1);
        CHECK(vsync);
        CHECK(samples == 4);
        CHECK_FALSE(bloom);
    }
}

TEST_CASE("scene::findNode and unusedId: the nodes by their ids")
{
    const Level level = testLevel();
    CHECK(kay::scene::findNode(level, 7) == 1);
    CHECK_FALSE(kay::scene::findNode(level, 2).has_value());
    CHECK(kay::scene::unusedId(level) == 8);
    CHECK(kay::scene::unusedId({}) == 1);
}
