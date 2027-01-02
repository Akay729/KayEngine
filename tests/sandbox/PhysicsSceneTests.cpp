// SPDX-License-Identifier: MIT
// The scene of --scene physics (sandbox/src/PhysicsScene.h, compiled into the tests): what falls, what stays,
// what rolls and what is carried, the balls, and everything back in its place.
#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "GameLoop.h"
#include "PhysicsScene.h"
#include "ScenePhysics.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/Character.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneBodies.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionShape.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::sandbox::PhysicsPlayground;
using kay::sandbox::SceneSetup;
using kay::scene::Entity;

[[nodiscard]] SceneSetup setUp()
{
    std::optional<SceneSetup> setup = kay::sandbox::setUpScene(kay::sandbox::kPhysicsSceneName, {});
    REQUIRE(setup.has_value());
    return std::move(*setup);
}

// The scene as the sandbox builds it, without the drawing.
struct Playground
{
    SceneSetup setup = setUp();
    kay::tests::PhysicsFixture physics;
    kay::scene::Scene scene;
    kay::game::TimeControl time;
    kay::sandbox::GameLoop game{scene, time, &physics.world};
    std::optional<PhysicsPlayground> objects;

    Playground()
    {
        const kay::io::FileSystem files;
        const std::vector<kay::physics::MeshShapes> shapes =
            kay::sandbox::collisionShapes(setup, files, physics.jobs);
        // As if another asset came first on the GPU.
        kay::scene::AssetPlacement placement;
        placement.firstMesh = 3;
        static_cast<void>(scene.addAsset(setup.asset, placement));
        CHECK(kay::game::addMeshBodies(scene.world(), physics.world, shapes, placement.firstMesh) ==
              setup.asset.nodes.size());
        objects.emplace(scene, physics.world, shapes, placement.firstMesh);
        scene.camera().position = setup.start.position;
        scene.camera().lookAt(setup.start.target);
    }

    void run(f32 seconds)
    {
        const auto steps = static_cast<u32>(std::lround(seconds * 60.0f));
        for (u32 i = 0; i < steps; ++i)
        {
            game.update(kay::game::kStepNanoseconds);
        }
    }
    [[nodiscard]] Entity find(std::string_view name) const
    {
        Entity found;
        scene.world().each<const kay::scene::Name>(
            [&](Entity entity, const kay::scene::Name& candidate)
            {
                if (candidate.text == name)
                {
                    found = entity;
                }
            });
        REQUIRE(found.isValid());
        return found;
    }
    [[nodiscard]] Vec3 positionOf(std::string_view name) const
    {
        return Vec3(kay::game::worldMatrix(scene.world(), find(name))[3]);
    }
    // Where everything that has a body is, in the order of the bodies.
    [[nodiscard]] std::vector<Mat4> places() const
    {
        std::vector<Mat4> result;
        scene.world().each<const kay::game::Body>(
            [&](Entity entity, const kay::game::Body&)
            { result.push_back(kay::game::worldMatrix(scene.world(), entity)); });
        return result;
    }
};

} // namespace

TEST_CASE("sandbox::makePhysicsScene: a scene that the program makes, with its lights and its view")
{
    CHECK_FALSE(kay::sandbox::namesSceneFile(kay::sandbox::kPhysicsSceneName));
    const SceneSetup setup = setUp();
    CHECK(setup.name == kay::sandbox::kPhysicsSceneName);
    CHECK_FALSE(setup.fromFile);
    CHECK_FALSE(setup.toLoad);
    CHECK(setup.lightsSavePaths.empty());
    REQUIRE(setup.lights.size() == 3u);
    CHECK(setup.lights[0].light.castsShadow);
    CHECK(setup.start.position.y > 1.0f);
    for (const kay::assets::SceneMesh& mesh : setup.asset.meshes)
    {
        CAPTURE(mesh.name);
        CHECK_FALSE(mesh.bounds.isEmpty());
        u32 indexCount = 0;
        for (const kay::assets::MeshPart& part : mesh.parts)
        {
            REQUIRE(part.material < setup.asset.materials.size());
            CHECK_FALSE(setup.asset.materials[part.material].surface.empty()); // for the sounds
            CHECK(part.firstIndex == indexCount);
            indexCount += part.indexCount;
        }
        CHECK(indexCount == mesh.indices.size());
        // Every triangle faces outwards, away from the center, and so do its normals.
        for (usize i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const auto corner = [&](usize offset) -> const kay::assets::MeshVertex&
            {
                return mesh.vertices[mesh.indices[i + offset]];
            };
            const auto position = [&](usize offset)
            {
                const auto& p = corner(offset).position;
                return Vec3(p[0], p[1], p[2]);
            };
            const Vec3 across = glm::cross(position(1) - position(0), position(2) - position(0));
            CHECK(glm::dot(across, position(0)) > 0.0f);
            CHECK(glm::dot(across, Vec3(corner(0).normal[0], corner(0).normal[1], corner(0).normal[2])) >
                  0.0f);
        }
    }
    // The twenty faces of the gem, and the twelve of the drum.
    const auto triangles = [&setup](std::string_view name)
    {
        const auto mesh = std::ranges::find(setup.asset.meshes, name, &kay::assets::SceneMesh::name);
        REQUIRE(mesh != setup.asset.meshes.end());
        return mesh->indices.size() / 3;
    };
    CHECK(triangles("Gem") == 20u);
    CHECK(triangles("Drum") == 2u * 8u + 10u * 2u);
    const kay::tests::ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::sandbox::setUpScene(kay::sandbox::kPhysicsSceneName, {}, nullptr, 2).has_value());
}

TEST_CASE("sandbox::PhysicsPlayground: the tower falls, the pyramid stands, the rest rolls or is carried")
{
    Playground playground;
    const Vec3 top = playground.positionOf("Pyramid crate 28");
    const Vec3 towerTop = playground.positionOf("Tower crate 9");
    const std::vector<std::string> rollers{"Sphere 1", "Sphere 3", "Capsule 1", "Capsule 3",
                                           "Gem 1",    "Gem 3",    "Drum 1",    "Drum 3"};
    for (const std::string& name : rollers)
    {
        CHECK(playground.positionOf(name).y > 1.0f);
    }
    // The platform goes and comes back in eight seconds: half of the way, then all of it.
    playground.run(4.0f);
    const Vec3 platform = playground.positionOf("Platform");
    CHECK(glm::distance(platform, Vec3(5.0f, 2.0f, -3.2f)) < 0.01f);
    for (const char* const name : {"Platform crate 1", "Platform crate 2", "Platform crate 3"})
    {
        CAPTURE(name);
        const Vec3 load = playground.positionOf(name) - platform;
        CHECK(load.y > 0.3f);
        CHECK(std::max(std::abs(load.x), std::abs(load.z)) < 1.1f);
    }
    playground.run(6.0f);
    CHECK(glm::distance(playground.positionOf("Pyramid crate 28"), top) < 0.05f);
    CHECK(playground.positionOf("Tower crate 9").y < 0.5f * towerTop.y);
    CHECK(playground.positionOf("Tower crate 9").x > towerTop.x + 1.0f);
    for (const std::string& name : rollers)
    {
        CAPTURE(name);
        const Vec3 place = playground.positionOf(name);
        CHECK(place.y < 0.6f);
        CHECK(place.z > 0.0f); // at the foot of the ramp, or past it
    }
    // Nothing leaves the floor.
    for (const Mat4& place : playground.places())
    {
        CHECK(place[3].y > -0.25f);
        CHECK(std::abs(place[3].x) < 8.3f);
        CHECK(place[3].z > -7.3f);
        CHECK(place[3].z < 21.5f);
    }
}

TEST_CASE("sandbox::PhysicsPlayground: the balls knock the pyramid over, and the reset puts everything back")
{
    Playground playground;
    const std::vector<Mat4> before = playground.places();
    const u32 bodies = playground.physics.world.stats().bodyCount;
    const Vec3 top = playground.positionOf("Pyramid crate 28");

    kay::scene::Camera& camera = playground.scene.camera();
    camera.position = Vec3(0.6f, 1.5f, 4.0f);
    camera.lookAt(Vec3(0.6f, 2.5f, -3.6f)); // it falls on the way
    playground.run(3.0f);                   // the tower falls across the way of the balls
    playground.objects->throwBall(camera);
    CHECK(playground.objects->ballCount() == 1u);
    CHECK(playground.physics.world.stats().bodyCount == bodies + 1);
    playground.run(0.1f);
    const Vec3 ball = playground.positionOf("Ball") - camera.position;
    CHECK(glm::length(ball) == doctest::Approx(0.5f + 0.1f * PhysicsPlayground::kBallSpeed).epsilon(0.02));
    CHECK(glm::dot(glm::normalize(ball), camera.forward()) > 0.999f);
    for (u32 i = 0; i < 5; ++i)
    {
        playground.objects->throwBall(camera);
        playground.run(0.4f);
    }
    playground.run(1.0f);
    // The balls go through it, and take the crates that they meet along: some stay up, as an arch does.
    u32 moved = 0;
    for (u32 i = 1; i <= 28; ++i)
    {
        const Vec3 place = playground.positionOf(std::format("Pyramid crate {}", i));
        moved += place.z < -4.0f ? 1u : 0u;
        CHECK(place.z > -7.0f); // the wall stops them
    }
    CHECK(moved >= 3u);

    playground.objects->reset();
    CHECK(playground.objects->ballCount() == 0u);
    CHECK(playground.physics.world.stats().bodyCount == bodies);
    CHECK((playground.places() == before));
    // The same steps give the same world: the pyramid stands again.
    playground.run(1.0f);
    CHECK(glm::distance(playground.positionOf("Pyramid crate 28"), top) < 0.05f);

    // One ball too many: the first makes room for it.
    for (u32 i = 0; i < PhysicsPlayground::kMaxBalls + 3; ++i)
    {
        playground.objects->throwBall(camera);
    }
    CHECK(playground.objects->ballCount() == PhysicsPlayground::kMaxBalls);
    CHECK(playground.physics.world.stats().bodyCount == bodies + PhysicsPlayground::kMaxBalls);
    playground.objects->reset();

    // Out of the scene, over the border: gone.
    camera.position = Vec3(0.0f, 3.0f, 20.0f);
    camera.lookAt(Vec3(0.0f, 3.0f, 24.0f));
    playground.objects->throwBall(camera);
    playground.run(1.0f);
    playground.objects->update();
    CHECK(playground.objects->ballCount() == 1u);
    playground.run(1.5f);
    playground.objects->update();
    CHECK(playground.objects->ballCount() == 0u);
    CHECK(playground.physics.world.stats().bodyCount == bodies);
}

TEST_CASE("sandbox::makePhysicsScene: who walks climbs what is green, and not what is red")
{
    Playground playground;
    const auto walkFrom = [&playground](const Vec3& feet, u32 steps, bool crouches = false)
    {
        kay::scene::World& world = playground.scene.world();
        kay::scene::EntityDesc desc;
        desc.transform = glm::translate(Mat4(1.0f), feet);
        const Entity walker = playground.scene.createEntity(desc);
        kay::game::addCharacter(world, playground.physics.world, walker);
        kay::game::CharacterInput input;
        input.move = {0.0f, 1.0f};
        input.yaw = kay::math::kPi; // towards +Z
        input.crouch = crouches;
        world.get<kay::game::Character>(walker)->setInput(input);
        for (u32 i = 0; i < steps; ++i)
        {
            kay::game::beginStep(world);
            kay::game::stepPhysics(world, playground.physics.world);
        }
        const Vec3 end = world.get<kay::game::Motion>(walker)->current().position;
        world.destroy(walker);
        return end;
    };
    // In front of each step, and then on it, or still in front.
    for (u32 i = 0; i < 5; ++i)
    {
        CAPTURE(i);
        const Vec3 end = walkFrom({-7.0f + 1.25f * static_cast<f32>(i), 0.0f, 16.0f}, 30);
        const f32 height = i < 3 ? 0.1f * static_cast<f32>(i + 1) : 0.0f;
        CHECK(end.y == doctest::Approx(height).epsilon(0.05));
    }
    // Up the stairs, and down from the ledge.
    CHECK(walkFrom({1.2f, 0.0f, 13.0f}, 80).y == doctest::Approx(1.6f).epsilon(0.02));
    const Vec3 landed = walkFrom({1.2f, 1.62f, 17.6f}, 60);
    CHECK(std::abs(landed.y) < 0.03f);
    CHECK(landed.z > 18.3f);
    for (u32 i = 0; i < 5; ++i)
    {
        CAPTURE(i);
        const Vec3 end = walkFrom({3.5f + static_cast<f32>(i), 0.0f, 13.0f}, 45);
        CHECK((end.y > 0.35f) == (i < 3));
    }
    // Under the low ceiling only who crouches.
    CHECK(walkFrom({-4.8f, 0.0f, 10.8f}, 120).z < 11.4f);
    CHECK(walkFrom({-4.8f, 0.0f, 10.8f}, 140, true).z > 13.0f);
    // The light crates go away, the heavy ones stay.
    for (const auto& [name, moves] :
         {std::pair{"Crate of 5 kg", true}, std::pair{"Crate of 25 kg", true},
          std::pair{"Crate of 80 kg", false}, std::pair{"Crate of 200 kg", false}})
    {
        CAPTURE(std::string(name));
        const Vec3 before = playground.positionOf(name);
        static_cast<void>(walkFrom(before - Vec3(0.0f, before.y, 1.0f), 90));
        const f32 way = playground.positionOf(name).z - before.z;
        CAPTURE(way);
        CHECK((moves ? way > 0.5f : way < 0.05f));
    }
}

TEST_CASE("sandbox::drawPhysicsSection: the buttons of the scene of the physics")
{
    Playground playground;
    kay::sandbox::SharedGame shared(playground.scene, playground.physics.world, playground.game,
                                    &*playground.objects);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    const auto frame = [&]
    {
        ImGui::NewFrame();
        if (ImGui::Begin("Panel"))
        {
            ImGui::SetNextItemOpen(true);
            kay::sandbox::drawPhysicsSection(playground.scene, playground.physics.world,
                                             playground.physics.library, 0.1, &shared);
        }
        ImGui::End();
        ImGui::EndFrame();
    };
    const auto press = [&](const char* item)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName("Panel")->GetID(item));
        frame();
        frame();
    };
    frame();
    frame();
    press("Throw a ball");
    CHECK(playground.objects->ballCount() == 1u);
    press("Put everything back");
    CHECK(playground.objects->ballCount() == 0u);
    ImGui::DestroyContext();
}
