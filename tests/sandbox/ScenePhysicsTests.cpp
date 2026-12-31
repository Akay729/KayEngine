// SPDX-License-Identifier: MIT
// What the sandbox does with the physics (sandbox/src/ScenePhysics.h, compiled into the tests): the shapes of
// its scenes, the bodies of what it shows, and the section "Physics" of the panel.
#include <filesystem>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "Cooker.h"
#include "GameLoop.h"
#include "ScenePhysics.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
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

using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::physics::BodyMotion;
using kay::physics::CollisionShape;
using kay::physics::MeshShapes;
using kay::sandbox::GameLoop;
using kay::sandbox::LookedAt;
using kay::sandbox::SceneSetup;
using kay::scene::Entity;
using kay::scene::Scene;

// An entity with the mesh 0, whose box is `box`.
[[nodiscard]] Entity addMesh(Scene& scene, const char* name, const Vec3& position,
                             const kay::math::Aabb& box = {Vec3(-0.5f), Vec3(0.5f)})
{
    kay::scene::EntityDesc desc;
    desc.name = name;
    desc.transform = glm::translate(Mat4(1.0f), position);
    const Entity entity = scene.createEntity(desc);
    scene.world().add(entity, kay::scene::MeshInstance(0, box));
    return entity;
}

} // namespace

TEST_CASE("sandbox::collisionShapes: the same for a cooked scene and for its source")
{
    kay::tests::PhysicsFixture physics;
    const kay::tests::ScratchDirectory scratch("kay-scene-physics");
    const std::filesystem::path scenes = scratch.path() / "scenes";
    std::error_code error;
    std::filesystem::create_directories(scenes, error);
    for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
    {
        REQUIRE(std::filesystem::copy_file(
            std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / name, scenes / name, error));
    }
    const kay::tests::ExpectedErrors expectedErrors; // the test scene warns on purpose
    kay::cook::CookOptions options;
    options.contentFolder = scratch.path();
    options.cookedFolder = scratch.path() / kay::assets::kCookedFolder;
    REQUIRE(kay::cook::cookContent(options, physics.jobs).has_value());
    kay::io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path()));

    const auto shapesOf = [&](bool cooked, bool stream)
    {
        kay::sandbox::SceneFolders folders;
        folders.content = scratch.path();
        folders.source = scratch.path();
        folders.cooked = cooked ? &files : nullptr;
        folders.stream = stream;
        const std::optional<SceneSetup> setup =
            kay::sandbox::setUpScene("scene.gltf", folders, &physics.jobs);
        REQUIRE(setup.has_value());
        CHECK(setup->toLoad == stream);
        const std::vector<MeshShapes> shapes = kay::sandbox::collisionShapes(*setup, files, physics.jobs);
        CHECK(shapes.size() == setup->asset.meshes.size());
        CHECK(kay::sandbox::physicsWorldFor(*setup).maxBodies > setup->asset.nodes.size());
        return shapes;
    };
    const std::vector<MeshShapes> source = shapesOf(false, false);
    REQUIRE_FALSE(source.empty());
    CHECK(source[0].surface.isValid());
    for (const bool stream : {false, true})
    {
        const std::vector<MeshShapes> cooked = shapesOf(true, stream);
        REQUIRE(cooked.size() == source.size());
        for (usize i = 0; i < source.size(); ++i)
        {
            CAPTURE(i);
            CHECK(cooked[i].surface.isValid() == source[i].surface.isValid());
            CHECK(cooked[i].surface.triangleCount() == source[i].surface.triangleCount());
            CHECK(cooked[i].solid.isValid() == source[i].solid.isValid());
            CHECK(cooked[i].solid.volume() == doctest::Approx(source[i].solid.volume()));
        }
    }
}

TEST_CASE("sandbox::collisionShapes: the cube and the spheres have theirs too")
{
    kay::tests::PhysicsFixture physics;
    const kay::io::FileSystem files;
    for (const std::string_view name : {std::string_view(), kay::sandbox::kSphereGridName})
    {
        kay::sandbox::SceneFolders folders;
        folders.content = std::filesystem::path(KAY_TEST_DATA_DIR).parent_path() / "content";
        const std::optional<SceneSetup> setup = kay::sandbox::setUpScene(name, folders, &physics.jobs);
        REQUIRE(setup.has_value());
        const std::vector<MeshShapes> shapes = kay::sandbox::collisionShapes(*setup, files, physics.jobs);
        REQUIRE(shapes.size() == setup->asset.meshes.size());
        CHECK(shapes[0].surface.isValid());
        CHECK(shapes[0].solid.canMove());
    }
}

TEST_CASE("sandbox::GameLoop: what turns with --spin is solid, and turns in the physics too")
{
    kay::tests::PhysicsFixture physics;
    Scene scene;
    kay::game::TimeControl time;
    GameLoop game(scene, time, &physics.world);
    // A plank 4 m long.
    const Entity plank =
        addMesh(scene, "Plank", Vec3(0.0f), {Vec3(-2.0f, -0.5f, -0.1f), Vec3(2.0f, 0.5f, 0.1f)});
    scene.updateTransforms();
    game.spinMeshes(90.0f);
    MeshShapes shapes;
    shapes.solid = CollisionShape::box({2.0f, 0.5f, 0.1f});
    REQUIRE(kay::game::addMeshBodies(scene.world(), physics.world, std::vector<MeshShapes>{shapes}) == 1u);
    CHECK((scene.world().get<kay::game::Body>(plank)->motion() == BodyMotion::Kinematic));

    // From in front it is 10 cm from the middle, and after a quarter of a turn, 2 m.
    const auto distance = [&]
    {
        const auto hit = physics.world.castRay({0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}, 10.0f);
        return hit ? hit->distance : -1.0f;
    };
    CHECK(distance() == doctest::Approx(4.9f));
    for (u32 i = 0; i < 60; ++i)
    {
        game.update(kay::game::kStepNanoseconds);
    }
    CHECK(distance() == doctest::Approx(3.0f).epsilon(1e-3));
    CHECK(game.physicsMilliseconds() > 0.0);
    CHECK(game.physicsMilliseconds() <= game.milliseconds());
    game.update(kay::game::kStepNanoseconds);
    CHECK(game.shownPhysicsMilliseconds() > 0.0);
    time.paused = true;
    game.update(kay::game::kStepNanoseconds);
    CHECK(game.physicsMilliseconds() == 0.0);
}

TEST_CASE("sandbox::lookAhead: what is in the middle of the image, in the section of the panel too")
{
    kay::tests::PhysicsFixture physics;
    Scene scene;
    kay::game::registerComponents(scene.world());
    scene.camera().position = Vec3(0.0f, 1.0f, 0.0f);
    scene.camera().lookAt(Vec3(0.0f, 1.0f, -1.0f));
    CHECK_FALSE(kay::sandbox::lookAhead(scene, physics.world).has_value());

    static_cast<void>(addMesh(scene, "Table", Vec3(0.0f, 1.0f, -3.0f)));
    MeshShapes shapes;
    shapes.surface = CollisionShape::box(Vec3(0.5f));
    REQUIRE(kay::game::addMeshBodies(scene.world(), physics.world, std::vector<MeshShapes>{shapes}) == 1u);
    std::optional<LookedAt> seen = kay::sandbox::lookAhead(scene, physics.world);
    REQUIRE(seen.has_value());
    CHECK(seen->name == "Table");
    CHECK(seen->distance == doctest::Approx(2.5f));

    // A body of nobody has no name.
    scene.camera().lookAt(Vec3(0.0f, 0.0f, -0.001f));
    static_cast<void>(physics.addFloor());
    seen = kay::sandbox::lookAhead(scene, physics.world);
    REQUIRE(seen.has_value());
    CHECK(seen->name.empty());
    CHECK(seen->distance == doctest::Approx(1.0f).epsilon(1e-3));

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    for (int i = 0; i < 3; ++i)
    {
        ImGui::NewFrame();
        if (ImGui::Begin("Panel"))
        {
            ImGui::SetNextItemOpen(true);
            kay::sandbox::drawPhysicsSection(scene, physics.world, physics.library, 0.1);
        }
        ImGui::End();
        ImGui::EndFrame();
    }
    ImGui::DestroyContext();
}
