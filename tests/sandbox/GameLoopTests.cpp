// SPDX-License-Identifier: MIT
// What moves in the scene of the sandbox (sandbox/src/GameLoop.h, compiled into the tests): the objects that
// turn on themselves, and the section "Game" of the panel, drawn in frames of ImGui that nothing displays.
#include <cmath>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "AllocationCounter.h"
#include "GameLoop.h"
#include "kay/core/Types.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::game::kStepNanoseconds;
using kay::game::TimeControl;
using kay::math::Mat4;
using kay::math::radians;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::sandbox::GameLoop;
using kay::scene::Entity;
using kay::scene::MeshInstance;
using kay::scene::Scene;
using kay::scene::WorldTransform;

// A box 2 m wide whose origin is at one of its corners.
constexpr kay::math::Aabb kBox{Vec3(0.0f), Vec3(2.0f)};

[[nodiscard]] Entity addBox(Scene& scene, const Mat4& transform, Entity parent = {})
{
    const Entity entity = scene.createEntity({"Box", parent, transform});
    scene.world().add(entity, MeshInstance(0, kBox));
    return entity;
}

// Where a point of the box is in the world.
[[nodiscard]] Vec3 pointOf(const Scene& scene, Entity entity, const Vec3& point)
{
    return Vec3(scene.world().get<WorldTransform>(entity)->matrix() * Vec4(point, 1.0f));
}

// Runs `count` frames of a step.
void run(GameLoop& game, Scene& scene, u32 count)
{
    for (u32 i = 0; i < count; ++i)
    {
        game.update(kStepNanoseconds);
        scene.updateTransforms();
    }
}

} // namespace

TEST_CASE("sandbox::GameLoop: --spin turns every mesh around the vertical through its middle")
{
    Scene scene;
    TimeControl time;
    GameLoop game(scene, time);
    const Entity box = addBox(scene, glm::translate(Mat4(1.0f), Vec3(5.0f, 0.0f, -3.0f)));
    // Inside a parent lying on its side and larger: the vertical is that of the world.
    kay::scene::EntityDesc desc;
    desc.transform =
        glm::rotate(Mat4(1.0f), radians(90.0f), Vec3(0.0f, 0.0f, 1.0f)) * glm::scale(Mat4(1.0f), Vec3(2.0f));
    const Entity parent = scene.createEntity(desc);
    const Entity child = addBox(scene, glm::translate(Mat4(1.0f), Vec3(1.0f, 2.0f, 3.0f)), parent);
    scene.updateTransforms();
    const Vec3 corner = pointOf(scene, box, Vec3(0.0f));
    const Vec3 childCorner = pointOf(scene, child, Vec3(0.0f));
    const Vec3 childMiddle = pointOf(scene, child, kBox.center());

    game.spinMeshes(90.0f);
    CHECK(scene.world().store<kay::game::Motion>().size() == 2);
    // A frame shows the state before the last step: 61 frames for the 60 steps of a second.
    run(game, scene, 61);
    CHECK(game.clock().stepCount() == 61);
    // A quarter of a turn to the left, seen from above: +X goes to -Z.
    const Vec3 middle(6.0f, 1.0f, -2.0f);
    CHECK(glm::distance(pointOf(scene, box, kBox.center()), middle) < 1e-4f);
    const Vec3 arm = corner - middle;
    CHECK(glm::distance(pointOf(scene, box, Vec3(0.0f)) - middle, Vec3(arm.z, arm.y, -arm.x)) < 1e-4f);
    const Vec3 childArm = childCorner - childMiddle;
    CHECK(glm::distance(pointOf(scene, child, kBox.center()), childMiddle) < 1e-3f);
    CHECK(glm::distance(pointOf(scene, child, Vec3(0.0f)) - childMiddle,
                        Vec3(childArm.z, childArm.y, -childArm.x)) < 1e-3f);

    // An hour later it is still in its place: three seconds more make a whole turn.
    run(game, scene, 60 * 60 * 60 / 10 + 180);
    CHECK(glm::distance(pointOf(scene, box, kBox.center()), middle) < 1e-4f);
}

TEST_CASE("sandbox::GameLoop: the pause, one step at a time, and half the speed")
{
    Scene scene;
    TimeControl time;
    GameLoop game(scene, time);
    const Entity box = addBox(scene, Mat4(1.0f));
    scene.updateTransforms();
    game.spinMeshes(60.0f); // a degree per step
    const auto degrees = [&]
    {
        const Vec3 axis(scene.world().get<WorldTransform>(box)->matrix()[0]);
        return kay::math::degrees(std::atan2(-axis.z, axis.x));
    };
    run(game, scene, 11);
    CHECK(degrees() == doctest::Approx(10.0f).epsilon(1e-3));
    time.paused = true;
    run(game, scene, 10);
    CHECK(degrees() == doctest::Approx(10.0f).epsilon(1e-3));
    // It has no velocity either: the frame before drew it in the same place.
    const WorldTransform& place = *scene.world().get<WorldTransform>(box);
    CHECK(place.previous() == place.matrix());
    ++time.singleSteps;
    run(game, scene, 10);
    CHECK(degrees() == doctest::Approx(11.0f).epsilon(1e-3));
    time.paused = false;
    time.speed = 0.5f;
    run(game, scene, 20);
    CHECK(degrees() == doctest::Approx(21.0f).epsilon(1e-3));
}

TEST_CASE("sandbox::GameLoop: a frame allocates no memory")
{
    Scene scene;
    TimeControl time;
    GameLoop game(scene, time);
    for (u32 i = 0; i < 100; ++i)
    {
        static_cast<void>(addBox(scene, glm::translate(Mat4(1.0f), Vec3(static_cast<f32>(i), 0.0f, 0.0f))));
    }
    scene.updateTransforms();
    game.spinMeshes(90.0f);
    run(game, scene, 3);
    const kay::tests::AllocationCounter allocations;
    run(game, scene, 100);
    CHECK(allocations.count() == 0);
}

TEST_CASE("sandbox::GameLoop: the section of the panel")
{
    Scene scene;
    TimeControl time;
    GameLoop game(scene, time);
    static_cast<void>(addBox(scene, Mat4(1.0f)));
    scene.updateTransforms();
    game.spinMeshes(90.0f);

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
            game.drawPanelSection();
        }
        ImGui::End();
        ImGui::EndFrame();
        run(game, scene, 1);
    };
    const auto press = [&](const char* item)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName("Panel")->GetID(item));
        frame();
        frame();
    };
    // Long enough for the averages of a second. Drawing it changes nothing.
    for (int i = 0; i < 70; ++i)
    {
        frame();
    }
    CHECK_FALSE(time.paused);
    CHECK(time.speed == 1.0f);
    CHECK(game.clock().stepCount() == 70);

    // The button works while the game is paused.
    press("One step");
    CHECK(game.clock().stepCount() == 72);
    press("Pause");
    CHECK(time.paused);
    const kay::u64 before = game.clock().stepCount();
    frame();
    CHECK(game.clock().stepCount() == before);
    press("One step");
    CHECK(game.clock().stepCount() == before + 1);
    press("Pause");
    CHECK_FALSE(time.paused);
    CHECK(game.clock().stepCount() > before + 1);
    ImGui::DestroyContext();
}
