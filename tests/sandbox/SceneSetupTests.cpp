// SPDX-License-Identifier: MIT
// How the sandbox sets up a scene of --scene (sandbox/src/SceneSetup.h, compiled into the tests): where the
// file is looked for, the box around the scene, and where the camera starts.
#include <array>
#include <cmath>
#include <filesystem>
#include <string>

#include <doctest/doctest.h>

#include "SceneSetup.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::assets::SceneAsset;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::sandbox::Bounds;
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

[[nodiscard]] Bounds box(const Vec3& min, const Vec3& max)
{
    Bounds bounds;
    bounds.add(min);
    bounds.add(max);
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
    CHECK(kay::sandbox::sceneBounds(asset).empty);

    // One mesh from (-1, 0, -0.5) to (1, 2, 0.5).
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    for (const std::array<f32, 3>& position :
         {std::array<f32, 3>{-1.0f, 0.0f, -0.5f}, std::array<f32, 3>{1.0f, 2.0f, 0.5f},
          std::array<f32, 3>{0.0f, 1.0f, 0.0f}})
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = position;
        mesh.vertices.push_back(vertex);
    }
    // A node without a mesh changes nothing.
    addNode(asset, kay::assets::kNoIndex, glm::translate(Mat4(1.0f), Vec3(100.0f, 0.0f, 0.0f)));
    CHECK(kay::sandbox::sceneBounds(asset).empty);

    addNode(asset, 0, glm::translate(Mat4(1.0f), Vec3(10.0f, 0.0f, 0.0f)));
    Bounds bounds = kay::sandbox::sceneBounds(asset);
    REQUIRE_FALSE(bounds.empty);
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
        const Bounds object = box(Vec3(-1.0f, 0.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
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
        const StartingView view = kay::sandbox::startingView(Bounds{}, fov);
        checkNear(view.position, Vec3(0.0f));
        checkNear(view.target, Vec3(0.0f, 0.0f, -1.0f));
    }
}
