// SPDX-License-Identifier: MIT
// How the sandbox sets up what --scene names (sandbox/src/SceneSetup.h, compiled into the tests): where the
// file is looked for, the box around the scene, where the camera starts, the cube and the sphere grid. The
// scenes with a file, and their lights, are in SceneLightsTests.cpp.
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include <doctest/doctest.h>

#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests folder (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::assets::SceneAsset;
using kay::math::Aabb;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::sandbox::SceneSetup;
using kay::sandbox::StartingView;

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CHECK(actual.x == doctest::Approx(expected.x));
    CHECK(actual.y == doctest::Approx(expected.y));
    CHECK(actual.z == doctest::Approx(expected.z));
}

[[nodiscard]] std::array<f32, 16> toArray(const Mat4& matrix)
{
    std::array<f32, 16> values{};
    for (u32 column = 0; column < 4; ++column)
    {
        for (u32 row = 0; row < 4; ++row)
        {
            values[column * 4 + row] =
                matrix[static_cast<Mat4::length_type>(column)][static_cast<Mat4::length_type>(row)];
        }
    }
    return values;
}

// A node of `asset` with mesh `mesh` (or none) placed by `world`.
void addNode(SceneAsset& asset, u32 mesh, const Mat4& world)
{
    kay::assets::Node& node = asset.nodes.emplace_back();
    node.name = "test: node";
    node.localTransform = toArray(world);
    node.worldTransform = toArray(world);
    node.mesh = mesh;
}

[[nodiscard]] Aabb box(const Vec3& min, const Vec3& max)
{
    Aabb bounds;
    bounds.expand(min);
    bounds.expand(max);
    return bounds;
}

} // namespace

TEST_CASE("sandbox::resolveScenePath: an existing file as it is, any other name in the scenes folder")
{
    const kay::tests::ScratchDirectory scratch("kay-scene-path");
    const std::filesystem::path file = scratch.path() / "room.glb";
    const std::array<std::byte, 1> byte = {std::byte{0}};
    REQUIRE(kay::writeBinaryFile(file, byte));
    const std::filesystem::path scenes = scratch.path() / "scenes";

    CHECK(kay::sandbox::resolveScenePath(file.string(), scenes) == file);
    CHECK(kay::sandbox::resolveScenePath("room.glb", scenes) == scenes / "room.glb");
    CHECK(kay::sandbox::resolveScenePath("missing/room.glb", scenes) == scenes / "missing" / "room.glb");
}

TEST_CASE("sandbox::sceneBounds: the meshes' boxes carried by their nodes")
{
    SceneAsset asset;
    CHECK(kay::sandbox::sceneBounds(asset).isEmpty());

    asset.meshes.emplace_back().bounds = box(Vec3(-1.0f, 0.0f, -0.5f), Vec3(1.0f, 2.0f, 0.5f));
    asset.meshes.emplace_back().name = "test: no triangles";
    // Nodes without a mesh, or with one that has no box, change nothing.
    addNode(asset, kay::assets::kNoIndex, glm::translate(Mat4(1.0f), Vec3(100.0f, 0.0f, 0.0f)));
    addNode(asset, 1, glm::translate(Mat4(1.0f), Vec3(100.0f, 0.0f, 0.0f)));
    CHECK(kay::sandbox::sceneBounds(asset).isEmpty());

    addNode(asset, 0, glm::translate(Mat4(1.0f), Vec3(10.0f, 0.0f, 0.0f)));
    Aabb bounds = kay::sandbox::sceneBounds(asset);
    REQUIRE_FALSE(bounds.isEmpty());
    checkNear(bounds.min, Vec3(9.0f, 0.0f, -0.5f));
    checkNear(bounds.max, Vec3(11.0f, 2.0f, 0.5f));

    // The same mesh again, turned a quarter around +Y and scaled twice: x becomes -z.
    const Mat4 turned =
        glm::rotate(glm::scale(Mat4(1.0f), Vec3(2.0f)), kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f));
    addNode(asset, 0, turned);
    bounds = kay::sandbox::sceneBounds(asset);
    checkNear(bounds.min, Vec3(-1.0f, 0.0f, -2.0f));
    checkNear(bounds.max, Vec3(11.0f, 4.0f, 2.0f));
    checkNear(bounds.center(), Vec3(5.0f, 2.0f, 0.0f));
    checkNear(bounds.size(), Vec3(12.0f, 4.0f, 4.0f));
}

TEST_CASE("sandbox::startingView: inside a room, in front of an object")
{
    const f32 fov = kay::math::radians(60.0f);

    SUBCASE("a room longer along Z: from its center towards -Z")
    {
        const StartingView view =
            kay::sandbox::startingView(box(Vec3(-4.0f, 0.0f, -7.0f), Vec3(2.0f, 3.0f, 7.0f)), fov);
        checkNear(view.position, Vec3(-1.0f, 1.5f, 0.0f));
        checkNear(view.target, Vec3(-1.0f, 1.5f, -1.0f));
    }
    SUBCASE("a room longer along X: towards -X")
    {
        const StartingView view =
            kay::sandbox::startingView(box(Vec3(0.0f, 0.0f, 0.0f), Vec3(10.0f, 2.5f, 4.0f)), fov);
        checkNear(view.position, Vec3(5.0f, 1.25f, 2.0f));
        checkNear(view.target, Vec3(4.0f, 1.25f, 2.0f));
    }
    SUBCASE("an object too low to stand in: from outside, at a distance where it fits the view")
    {
        const Aabb object = box(Vec3(-1.0f, 0.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
        const StartingView view = kay::sandbox::startingView(object, fov);
        checkNear(view.target, object.center());
        const Vec3 offset = view.position - object.center();
        CHECK(offset.x > 0.0f);
        CHECK(offset.y > 0.0f);
        CHECK(offset.z > 0.0f);
        // The sphere around the box touches the edges of the vertical field of view.
        const f32 radius = glm::length(object.size()) * 0.5f;
        CHECK(glm::length(offset) * std::sin(fov * 0.5f) == doctest::Approx(radius));
    }
    SUBCASE("nothing: from the origin towards -Z")
    {
        const StartingView view = kay::sandbox::startingView(Aabb{}, fov);
        checkNear(view.position, Vec3(0.0f));
        checkNear(view.target, Vec3(0.0f, 0.0f, -1.0f));
    }
}

TEST_CASE("sandbox::levelView: standing in the first cell, in front of its first portal")
{
    const f32 fov = kay::math::radians(60.0f);
    SceneAsset asset;
    checkNear(kay::sandbox::levelView(asset, fov).position, Vec3(0.0f));
    asset.cells.emplace_back().bounds = box(Vec3(2.0f, 1.0f, 0.0f), Vec3(6.0f, 5.0f, 8.0f));
    asset.cells.emplace_back().bounds = box(Vec3(6.0f, 1.0f, 0.0f), Vec3(9.0f, 5.0f, 8.0f));
    StartingView view = kay::sandbox::levelView(asset, fov);
    CHECK(view.verticalFov == fov);
    checkNear(view.position, Vec3(4.0f, 2.7f, 4.0f));
    checkNear(view.target, Vec3(4.0f, 2.7f, 3.0f)); // no portal: along -Z

    kay::assets::Portal& elsewhere = asset.portals.emplace_back();
    elsewhere.cells = {1, 1};
    elsewhere.corners = {Vec3(0.0f), Vec3(1.0f), Vec3(2.0f)};
    kay::assets::Portal& portal = asset.portals.emplace_back();
    portal.cells = {1, 0};
    portal.corners = {{6.0f, 1.0f, 1.0f}, {6.0f, 1.0f, 3.0f}, {6.0f, 3.0f, 3.0f}, {6.0f, 3.0f, 1.0f}};
    view = kay::sandbox::levelView(asset, fov);
    checkNear(view.target, Vec3(6.0f, 2.7f, 2.0f)); // level, whatever the height of the door

    asset.cells[0].bounds.max.y = 2.0f; // a duct: at half its height
    checkNear(kay::sandbox::levelView(asset, fov).position, Vec3(4.0f, 1.5f, 4.0f));
}

TEST_CASE("sandbox::givesLuminances: only a scene with a material that has an emissive strength")
{
    SceneAsset asset;
    CHECK_FALSE(kay::sandbox::givesLuminances(asset));
    asset.materials.emplace_back().emissiveFactor = {1.0f, 1.0f, 1.0f};
    CHECK_FALSE(kay::sandbox::givesLuminances(asset));
    asset.materials.emplace_back().emissiveStrength = 60.0f;
    CHECK(kay::sandbox::givesLuminances(asset));
}

TEST_CASE("sandbox::setUpScene: a level starts in its first room")
{
    const kay::tests::ScratchDirectory scratch("kay-level");
    const std::filesystem::path file =
        std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb";
    const std::optional<SceneSetup> setup =
        kay::sandbox::setUpScene(file.string(), {scratch.path(), scratch.path()});
    REQUIRE(setup.has_value());
    REQUIRE_FALSE(setup->asset.cells.empty());
    const Aabb& room = setup->asset.cells.front().bounds;
    CHECK(setup->start.position.x == doctest::Approx(room.center().x));
    CHECK(setup->start.position.y == doctest::Approx(kay::sandbox::kEyeHeight));
    CHECK(setup->start.position.z == doctest::Approx(room.center().z));
    CHECK_FALSE(setup->lights.empty());
}

TEST_CASE("sandbox::frontView: straight in front of the box, with its front face in view")
{
    const f32 fov = kay::math::radians(20.0f);
    const Aabb bounds = box(Vec3(-1.0f, 2.0f, -0.5f), Vec3(3.0f, 4.0f, 0.5f));
    const StartingView view = kay::sandbox::frontView(bounds, fov);
    CHECK(view.verticalFov == fov);
    checkNear(view.target, bounds.center());
    CHECK(view.position.x == bounds.center().x);
    CHECK(view.position.y == bounds.center().y);
    // Half the height of the view where the front face is: that of the box, and a tenth more.
    const f32 distance = view.position.z - bounds.max.z;
    CHECK(distance * std::tan(fov * 0.5f) == doctest::Approx(1.1f));
    // Nothing to look at: from the origin, as startingView.
    checkNear(kay::sandbox::frontView(Aabb{}, fov).position, Vec3(0.0f));
}

TEST_CASE("sandbox::setUpScene: many copies of the spheres and of the cube, side by side")
{
    const kay::tests::ScratchDirectory scratch("kay-scene-copies");
    const std::optional<SceneSetup> one =
        kay::sandbox::setUpScene("spheres", {scratch.path(), scratch.path()});
    const std::optional<SceneSetup> five =
        kay::sandbox::setUpScene("spheres", {scratch.path(), scratch.path()}, nullptr, 5);
    REQUIRE(one.has_value());
    REQUIRE(five.has_value());
    const auto meshNodes = [](const SceneAsset& asset)
    {
        u32 count = 0;
        for (const kay::assets::Node& node : asset.nodes)
        {
            count += node.mesh != kay::assets::kNoIndex ? 1u : 0u;
        }
        return count;
    };
    CHECK(meshNodes(one->asset) == 49u);
    CHECK(meshNodes(five->asset) == 5u * 49u);
    // The same meshes, materials and lights.
    CHECK(five->asset.meshes.size() == one->asset.meshes.size());
    CHECK(five->asset.materials.size() == one->asset.materials.size());
    CHECK(five->lights.size() == one->lights.size());
    // Three columns and two rows, a quarter of a grid apart, around the origin.
    const Aabb single = kay::sandbox::sceneBounds(one->asset);
    const Aabb all = kay::sandbox::sceneBounds(five->asset);
    CHECK(all.size().x == doctest::Approx(single.size().x * (1.0f + 2.0f * 1.25f)));
    CHECK(all.size().y == doctest::Approx(single.size().y * (1.0f + 1.25f)));
    CHECK(all.size().z == doctest::Approx(single.size().z));
    checkNear(all.center(), single.center());
    CHECK(five->start.position.z > one->start.position.z);

    // The cube, with the texture it needs, and the limit.
    const std::filesystem::path content = std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content";
    const std::optional<SceneSetup> cubes =
        kay::sandbox::setUpScene("", {content, content}, nullptr, kay::sandbox::kMaxCopiedNodes);
    REQUIRE(cubes.has_value());
    CHECK(meshNodes(cubes->asset) == kay::sandbox::kMaxCopiedNodes);
    const kay::tests::ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::sandbox::setUpScene("spheres", {content, content}, nullptr, 409).has_value());
    CHECK_FALSE(kay::sandbox::setUpScene("room.glb", {content, content}, nullptr, 2).has_value());
}

TEST_CASE("sandbox::setUpScene: the cube without a name, the sphere grid with its own")
{
    const kay::tests::ScratchDirectory scratch("kay-scene-setup");
    std::error_code error;
    REQUIRE(std::filesystem::create_directory(scratch.path() / "textures", error));
    REQUIRE(std::filesystem::copy_file(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" /
                                           "rgba_2x2.png",
                                       scratch.path() / "textures" / "checker.png", error));

    const std::optional<SceneSetup> cube = kay::sandbox::setUpScene("", {scratch.path(), scratch.path()});
    REQUIRE(cube.has_value());
    CHECK(cube->name == "cube");
    CHECK_FALSE(cube->fromFile);
    CHECK_FALSE(kay::sandbox::namesSceneFile(""));
    REQUIRE(cube->asset.meshes.size() == 1);
    CHECK((cube->asset.meshes[0].bounds == box(Vec3(-0.5f), Vec3(0.5f))));
    CHECK((cube->asset.meshes[0].parts[0].bounds == cube->asset.meshes[0].bounds));
    REQUIRE(cube->asset.images.size() == 1);
    CHECK(cube->asset.images[0].image.width == 2);
    CHECK(cube->asset.images[0].image.levels.size() == 2);
    // Without its largest level.
    const std::optional<SceneSetup> small =
        kay::sandbox::setUpScene("", {scratch.path(), scratch.path()}, nullptr, 1, 1);
    REQUIRE(small.has_value());
    REQUIRE(small->asset.images.size() == 1);
    CHECK(small->asset.images[0].image.width == 1);
    CHECK(small->asset.images[0].image.levels.size() == 1);
    CHECK(cube->lights.empty());
    CHECK(cube->lightsSavePaths.empty());

    const std::optional<SceneSetup> spheres =
        kay::sandbox::setUpScene("spheres", {scratch.path(), scratch.path()});
    REQUIRE(spheres.has_value());
    CHECK(spheres->name == "spheres");
    CHECK_FALSE(spheres->fromFile);
    CHECK_FALSE(kay::sandbox::namesSceneFile("spheres"));
    CHECK(kay::sandbox::namesSceneFile("room.glb"));
    CHECK(spheres->asset.meshes.size() == 49);
    CHECK(spheres->lights.size() == 2);
    CHECK(spheres->asset.lights.empty());
    CHECK(spheres->lightsSavePaths.empty());
    // The camera stands on the axis of the grid, in front of it.
    CHECK(spheres->start.position.x == doctest::Approx(0.0f));
    CHECK(spheres->start.position.y == doctest::Approx(0.0f));
    CHECK(spheres->start.position.z > 1.0f);

    const kay::tests::ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::sandbox::setUpScene("", {scratch.path() / "missing", scratch.path()}).has_value());
    CHECK_FALSE(kay::sandbox::setUpScene("missing.glb", {scratch.path(), scratch.path()}).has_value());
}

TEST_CASE("sandbox::sceneHash: the same for the same scene, and another one for any change that matters")
{
    const kay::tests::ScratchDirectory scratch;
    const auto setUp = [&scratch](u32 copies)
    {
        return kay::sandbox::setUpScene("spheres", {scratch.path(), scratch.path()}, nullptr, copies);
    };
    std::optional<SceneSetup> one = setUp(1);
    const std::optional<SceneSetup> same = setUp(1);
    const std::optional<SceneSetup> more = setUp(2);
    REQUIRE((one.has_value() && same.has_value() && more.has_value()));
    const kay::u64 hash = kay::sandbox::sceneHash(*one);
    CHECK(kay::sandbox::sceneHash(*same) == hash);
    CHECK(kay::sandbox::sceneHash(*more) != hash);

    // What nobody shares may be different.
    one->asset.nodes.front().name = "another name";
    one->lightsSavePaths.emplace_back("elsewhere.gltf");
    CHECK(kay::sandbox::sceneHash(*one) == hash);
    one->asset.nodes.front().worldTransform[12] += 0.5f;
    CHECK(kay::sandbox::sceneHash(*one) != hash);
    one->asset.nodes.front().worldTransform = same->asset.nodes.front().worldTransform;
    CHECK(kay::sandbox::sceneHash(*one) == hash);
    one->asset.nodes.back().mass = 3.0f;
    CHECK(kay::sandbox::sceneHash(*one) != hash);
}
