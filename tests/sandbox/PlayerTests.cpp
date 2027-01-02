// SPDX-License-Identifier: MIT
// Who walks in the sandbox (sandbox/src/Player.h, compiled into the tests): from the keys to the camera, in
// first and in third person, and back to the free camera.
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <set>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "AllocationCounter.h"
#include "GameLoop.h"
#include "Player.h"
#include "PlayerInput.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "SharedGame.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/game/Body.h"
#include "kay/game/CharacterSettings.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/GameCVars.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/scene/Components.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::math::Vec3;
using kay::platform::Key;
using kay::sandbox::Player;
using kay::sandbox::PlayerView;

constexpr f32 kFrame = kay::game::kStepSeconds;

// The sandbox without the drawing: a floor of 20 by 20 meters at y = 0, and the camera above its middle.
struct Sandbox
{
    kay::tests::ScratchDirectory scratch{"player"};
    kay::io::FileSystem files;
    kay::tests::PhysicsFixture physics;
    kay::scene::Scene scene;
    kay::game::TimeControl time;
    kay::sandbox::GameLoop game{scene, time, &physics.world};
    kay::sandbox::PlayerInput input{files, false};
    kay::game::CharacterSettings settings;
    kay::sandbox::SharedGame shared{scene, physics.world, game, nullptr};
    Player player{shared, scene, physics.world, input, settings, 7};
    kay::platform::Input devices;
    kay::game::InputAccess access;

    Sandbox()
    {
        REQUIRE(files.mount("content", std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content"));
        REQUIRE(input.load());
        physics.addFloor();
        game.setPlayer(&player);
        scene.camera().position = {1.0f, 2.5f, 1.0f};
        scene.camera().verticalFov = 0.9f;
    }

    // As the main loop: the devices are told first, with `devices`.
    void frame()
    {
        input.update(devices, kay::game::kStepNanoseconds, access);
        player.beginFrame();
        game.update(kay::game::kStepNanoseconds);
        player.endFrame(game.clock().alpha(), kFrame);
        scene.updateTransforms();
        devices.beginFrame();
    }
    void run(u32 frames)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            frame();
        }
    }
    void press(Key key)
    {
        devices.onKey(key, true);
        frame();
        devices.onKey(key, false);
        frame();
    }
    [[nodiscard]] const kay::scene::Camera& camera() const { return scene.camera(); }
    [[nodiscard]] u32 meshes() const
    {
        const auto* const store = &scene.world().store<kay::scene::MeshInstance>();
        return static_cast<u32>(store->size());
    }
};

} // namespace

TEST_CASE("sandbox::Player: from the free camera to first and third person, and back")
{
    Sandbox sandbox;
    sandbox.run(3);
    CHECK_FALSE(sandbox.player.isWalking());
    CHECK((sandbox.camera().position == Vec3(1.0f, 2.5f, 1.0f)));
    const u32 bodies = sandbox.physics.world.stats().bodyCount;

    sandbox.press(Key::P);
    REQUIRE(sandbox.player.isWalking());
    CHECK((sandbox.player.view() == PlayerView::FirstPerson));
    sandbox.run(10);
    CHECK(glm::distance(sandbox.camera().position, Vec3(1.0f, 1.65f, 1.0f)) < 0.03f);
    CHECK(sandbox.camera().verticalFov == doctest::Approx(kay::math::radians(60.0f)));
    CHECK(sandbox.meshes() == 0u);
    CHECK(sandbox.physics.world.stats().bodyCount == bodies + 1);

    // Forward, along -Z; the free camera does not take the keys any more.
    sandbox.devices.onKey(Key::W, true);
    sandbox.run(60);
    sandbox.devices.onKey(Key::W, false);
    CHECK(sandbox.camera().position.z == doctest::Approx(-1.9f).epsilon(0.05));
    CHECK(sandbox.camera().position.y == doctest::Approx(1.65f).epsilon(0.02));
    sandbox.run(10);

    // In third person its body is there, and the camera behind it.
    const Vec3 eyes = sandbox.camera().position;
    sandbox.press(Key::V);
    CHECK((sandbox.player.view() == PlayerView::ThirdPerson));
    CHECK(sandbox.meshes() == 1u);
    CHECK(glm::distance(sandbox.camera().position, eyes + Vec3(0.0f, 0.25f, 2.5f)) < 0.05f);
    sandbox.press(Key::V);
    CHECK(sandbox.meshes() == 0u);
    CHECK(glm::distance(sandbox.camera().position, eyes) < 0.05f);

    // Free again, from there.
    sandbox.press(Key::V);
    const Vec3 last = sandbox.camera().position;
    sandbox.press(Key::P);
    CHECK_FALSE(sandbox.player.isWalking());
    CHECK((sandbox.camera().position == last));
    CHECK(sandbox.camera().verticalFov == 0.9f);
    CHECK(sandbox.meshes() == 0u);
    CHECK(sandbox.physics.world.stats().bodyCount == bodies);
}

TEST_CASE("sandbox::Player: the mouse turns the view without a button, until Tab frees it")
{
    Sandbox sandbox;
    sandbox.devices.onMouseMove(100.0f, 100.0f, 40.0f, 0.0f);
    sandbox.frame();
    CHECK(sandbox.camera().yaw == 0.0f);
    CHECK_FALSE(sandbox.input.holdsMouse());

    sandbox.press(Key::P);
    sandbox.devices.onMouseMove(100.0f, 100.0f, 40.0f, 0.0f);
    sandbox.frame();
    CHECK(sandbox.camera().yaw == doctest::Approx(-0.1f));
    CHECK(sandbox.input.holdsMouse());
    CHECK_FALSE(sandbox.player.isMouseFree());

    sandbox.press(Key::Tab);
    CHECK(sandbox.player.isMouseFree());
    sandbox.access.mouse = false; // as the main loop does then
    sandbox.devices.onMouseMove(100.0f, 100.0f, 40.0f, 0.0f);
    sandbox.frame();
    CHECK(sandbox.camera().yaw == doctest::Approx(-0.1f));
    CHECK_FALSE(sandbox.input.holdsMouse());
    sandbox.press(Key::Tab);
    CHECK_FALSE(sandbox.player.isMouseFree());
    // Who starts again finds it taken.
    sandbox.press(Key::Tab);
    sandbox.press(Key::P);
    CHECK_FALSE(sandbox.player.isMouseFree());
}

TEST_CASE("sandbox::Player: a key pressed during the pause is not for later")
{
    Sandbox sandbox;
    sandbox.press(Key::P);
    sandbox.run(5);
    sandbox.time.paused = true;
    sandbox.press(Key::Space);
    sandbox.run(3);
    sandbox.time.paused = false;
    f32 highest = 0.0f;
    const auto jumped = [&]
    {
        for (u32 i = 0; i < 30; ++i)
        {
            sandbox.frame();
            highest = std::max(highest, sandbox.camera().position.y);
        }
        return highest > 2.0f;
    };
    CHECK_FALSE(jumped());
    sandbox.press(Key::Space);
    CHECK(jumped());
}

TEST_CASE("sandbox::Player: where nobody can stand it does not start, and who falls goes back")
{
    Sandbox sandbox;
    sandbox.scene.camera().position = {40.0f, 2.0f, 0.0f};
    {
        const kay::tests::ExpectedErrors expectedErrors;
        sandbox.press(Key::P);
    }
    CHECK_FALSE(sandbox.player.isWalking());

    sandbox.scene.camera().position = {8.0f, 2.0f, 0.0f};
    sandbox.scene.camera().yaw = -0.5f * kay::math::kPi; // along +X
    REQUIRE(sandbox.player.enter(PlayerView::ThirdPerson));
    sandbox.devices.onKey(Key::W, true);
    sandbox.run(90);
    CHECK(sandbox.camera().position.y < 0.0f);
    sandbox.devices.onKey(Key::W, false);
    sandbox.run(150);
    CHECK(sandbox.camera().position.y > 1.5f);
    CHECK((sandbox.player.view() == PlayerView::ThirdPerson));
    CHECK(sandbox.meshes() == 1u);
}

TEST_CASE("sandbox::Player: what is in front, within reach, for a moment")
{
    Sandbox sandbox;
    kay::scene::EntityDesc desc;
    desc.name = "Box";
    desc.transform = glm::translate(kay::math::Mat4(1.0f), Vec3(1.0f, 1.65f, -1.0f));
    const kay::scene::Entity box = sandbox.scene.createEntity(desc);
    kay::physics::BodyDesc body;
    body.shape = kay::physics::CollisionShape::box(Vec3(0.5f));
    REQUIRE(kay::game::addBody(sandbox.scene.world(), sandbox.physics.world, box, body));

    sandbox.press(Key::E);
    CHECK_FALSE(sandbox.player.reached().has_value()); // nobody walks
    for (const PlayerView view : {PlayerView::FirstPerson, PlayerView::ThirdPerson})
    {
        CAPTURE(static_cast<int>(view));
        REQUIRE(sandbox.player.enter(view));
        sandbox.run(5);
        CHECK_FALSE(sandbox.player.reached().has_value());
        sandbox.press(Key::E);
        REQUIRE(sandbox.player.reached().has_value());
        CHECK((sandbox.player.reached()->entity == box));
        const f32 fromCamera = view == PlayerView::FirstPerson ? 1.5f : 4.0f;
        CHECK(sandbox.player.reached()->distance == doctest::Approx(fromCamera).epsilon(0.03));
        sandbox.run(100);
        CHECK_FALSE(sandbox.player.reached().has_value());
        sandbox.player.leave();
        sandbox.scene.camera().position = {1.0f, 2.5f, 1.0f};
    }
    // Too far.
    sandbox.scene.camera().position = {1.0f, 2.5f, 2.0f};
    REQUIRE(sandbox.player.enter(PlayerView::FirstPerson));
    sandbox.run(5);
    sandbox.press(Key::E);
    CHECK_FALSE(sandbox.player.reached().has_value());
}

TEST_CASE("sandbox::Player: it walks where it is told, wherever it looks")
{
    Sandbox sandbox;
    REQUIRE(sandbox.player.enter(PlayerView::FirstPerson));
    sandbox.scene.camera().yaw = 1.0f;
    sandbox.player.walkTowards({0.02f, 0.0f, 0.0f}); // how far does not count
    sandbox.run(60);
    CHECK(sandbox.camera().position.x == doctest::Approx(3.9f).epsilon(0.05));
    CHECK(sandbox.camera().position.z == doctest::Approx(1.0f).epsilon(0.02));
    sandbox.player.walkTowards(Vec3(0.0f));
    sandbox.run(30);
    const Vec3 stopped = sandbox.camera().position;
    sandbox.run(30);
    CHECK(glm::distance(sandbox.camera().position, stopped) < 0.001f);
}

TEST_CASE("sandbox::Player: the hand does not reach through a wall")
{
    Sandbox sandbox;
    sandbox.scene.camera().position = {0.0f, 2.0f, 0.0f};
    REQUIRE(sandbox.player.enter(PlayerView::FirstPerson));
    sandbox.run(2);
    const Vec3 eyes = sandbox.camera().position;
    CHECK(glm::distance(sandbox.player.hand(0.2f), eyes + Vec3(0.0f, -0.1f, -0.55f)) < 0.01f);
    kay::physics::BodyDesc wall;
    wall.shape = kay::physics::CollisionShape::box({3.0f, 3.0f, 0.05f});
    wall.pose.position = {0.0f, 1.5f, -0.45f};
    REQUIRE(sandbox.physics.world.createBody(wall).isValid());
    CHECK(sandbox.player.hand(0.2f).z == doctest::Approx(-0.2f).epsilon(0.05));
}

TEST_CASE("sandbox::Player: the frames of who walks allocate no memory")
{
    Sandbox sandbox;
    REQUIRE(sandbox.player.enter(PlayerView::ThirdPerson));
    sandbox.devices.onKey(Key::W, true);
    sandbox.run(20);
    const kay::tests::AllocationCounter allocations;
    sandbox.run(60);
    CHECK(allocations.count() == 0);
}

TEST_CASE("sandbox::makePlayerAsset: a body as tall as the character, with its feet at the origin")
{
    const kay::assets::SceneAsset asset = kay::sandbox::makePlayerAsset();
    CHECK(asset.nodes.empty());
    // One for each player, and no two of the same color.
    REQUIRE(asset.meshes.size() == kay::sandbox::kPlayerColors);
    std::set<std::array<kay::f32, 4>> colors;
    for (const kay::assets::SceneMesh& mesh : asset.meshes)
    {
        CHECK(mesh.bounds.min.y == doctest::Approx(0.0f));
        CHECK(mesh.bounds.max.y == doctest::Approx(1.8f));
        CHECK(mesh.bounds.min.z < -mesh.bounds.max.z); // the visor is in front, towards -Z
        REQUIRE(mesh.parts.size() == 2u);
        CHECK(mesh.parts[1].firstIndex == mesh.parts[0].indexCount);
        CHECK(mesh.parts[0].indexCount + mesh.parts[1].indexCount == mesh.indices.size());
        colors.insert(asset.materials[mesh.parts[0].material].baseColorFactor);
    }
    CHECK(colors.size() == asset.meshes.size());

    CHECK((kay::sandbox::parsePlayerView("first") == PlayerView::FirstPerson));
    CHECK((kay::sandbox::parsePlayerView("third") == PlayerView::ThirdPerson));
    CHECK_FALSE(kay::sandbox::parsePlayerView("second").has_value());
}

TEST_CASE("sandbox::Player: the section of the panel, and the variables")
{
    Sandbox sandbox;
    kay::CVarRegistry variables;
    kay::game::registerCVars(variables, sandbox.settings);
    static_cast<void>(variables.setFromText("player.fieldOfView", "200"));
    CHECK(sandbox.settings.fieldOfView == kay::game::kMaxFieldOfView);
    CHECK(variables.setFromText("player.fieldOfView", "75").succeeded);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = kFrame;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    const auto draw = [&]
    {
        sandbox.frame();
        ImGui::NewFrame();
        if (ImGui::Begin("Panel"))
        {
            ImGui::SetNextItemOpen(true);
            sandbox.player.drawPanelSection();
        }
        ImGui::End();
        ImGui::EndFrame();
    };
    const auto press = [&](const char* item)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName("Panel")->GetID(item));
        draw();
        draw();
    };
    draw();
    draw();
    press("Walk from here (P)");
    REQUIRE(sandbox.player.isWalking());
    draw();
    CHECK(sandbox.camera().verticalFov == doctest::Approx(kay::math::radians(75.0f)));
    press("Third person (V)");
    CHECK((sandbox.player.view() == PlayerView::ThirdPerson));
    CHECK(sandbox.meshes() == 1u);
    press("Back to the free camera (P)");
    CHECK_FALSE(sandbox.player.isWalking());
    ImGui::DestroyContext();
}
