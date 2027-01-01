// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <glm/gtc/quaternion.hpp>

#include "LevelEdits.h"
#include "PlaySession.h"
#include "editor/EditorFixture.h"
#include "kay/game/Body.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::editor::PlaySession;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::MouseButton;
using kay::scene::Level;
using kay::scene::LevelNode;

// An editor with a level in which one can walk: the panel of the tests lies down and becomes a floor of 40 m
// on a side at a height of 0, with a start in the middle that looks along -Z.
struct PlayFixture : kay::tests::EditorFixture
{
    Input input;

    explicit PlayFixture(bool withFloor = true)
    {
        present.window->setSize(1280, 720);
        editor->settings().resolutionScale = 0.25f; // nobody looks at the image, which a CPU draws slowly
        REQUIRE(editor->openLevel(levelPath()));
        Level level = editor->document().level();
        if (withFloor)
        {
            LevelNode floor;
            floor.name = "Floor";
            floor.mesh = node("PanelNode").mesh;
            floor.rotation = glm::angleAxis(kay::math::radians(-90.0f), Vec3(1.0f, 0.0f, 0.0f));
            floor.scale = Vec3(40.0f);
            kay::editor::addNode(level, floor);
        }
        LevelNode start;
        start.name = "Start";
        start.start = true;
        kay::editor::addNode(level, start);
        REQUIRE(editor->document().change(level, "Prepare"));
        frames(5); // the windows find their places
    }

    [[nodiscard]] const LevelNode& node(std::string_view name) const
    {
        const auto& nodes = editor->document().level().nodes;
        const auto found = std::ranges::find(nodes, name, &LevelNode::name);
        REQUIRE(found != nodes.end());
        return *found;
    }

    template <typename Fill>
    void act(Fill&& fill)
    {
        input.beginFrame();
        fill();
        frame(&input);
    }

    void wait(u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            act([] {});
        }
    }

    void press(Key key)
    {
        act([&] { input.onKey(key, true); });
        act([&] { input.onKey(key, false); });
    }

    // The keys of the menu Play.
    void pressWithCtrl(Key key, bool withShift = false)
    {
        act(
            [&]
            {
                input.onKey(Key::LeftCtrl, true);
                input.onKey(Key::LeftShift, withShift);
            });
        press(key);
        act(
            [&]
            {
                input.onKey(Key::LeftCtrl, false);
                input.onKey(Key::LeftShift, false);
            });
    }

    [[nodiscard]] PlaySession& play() const
    {
        REQUIRE(editor->play() != nullptr);
        return *editor->play();
    }

    [[nodiscard]] Vec3 feet() const
    {
        REQUIRE(play().character() != nullptr);
        return play().character()->body().position();
    }
};

[[nodiscard]] Mat4 worldOf(const kay::scene::Scene& scene, kay::scene::Entity entity)
{
    const auto* const transform = scene.world().get<kay::scene::WorldTransform>(entity);
    REQUIRE(transform != nullptr);
    return transform->matrix();
}

} // namespace

TEST_CASE("editor::PlaySession: what falls in the game does not fall in the level")
{
    PlayFixture fixture;
    {
        // A weight of 5 kg, which nothing holds.
        Level level = fixture.editor->document().level();
        LevelNode weight;
        weight.name = "Weight";
        weight.mesh = fixture.node("PanelNode").mesh;
        weight.position = Vec3(4.0f, 6.0f, 0.0f);
        weight.mass = 5.0f;
        kay::editor::addNode(level, weight);
        REQUIRE(fixture.editor->document().change(level, "Add a weight"));
    }
    fixture.wait(2);
    const Level before = fixture.editor->document().level();
    const std::string step = fixture.editor->document().history().undoName();
    const u32 weight = fixture.node("Weight").id;
    const usize index = *kay::scene::findNode(before, weight);
    kay::editor::LevelScene& shown = fixture.editor->levelScene();
    const kay::scene::Camera camera = shown.camera();
    const Mat4 place = worldOf(shown.scene(), shown.entity(weight));
    const u32 generation = shown.generation();

    fixture.editor->startPlaying();
    {
        PlaySession& play = fixture.play();
        REQUIRE(play.entities().size() == before.nodes.size());
        const kay::scene::Entity entity = play.entities()[index];
        const auto* const body = play.scene().world().get<kay::game::Body>(entity);
        REQUIRE(body != nullptr);
        CHECK((body->motion() == kay::physics::BodyMotion::Dynamic));
        CHECK(play.physics().stats().bodyCount > 1);
        CHECK((worldOf(play.scene(), entity) == place));
        // It sleeps until something touches it, as in the game.
        play.physics().addImpulse(body->id(), Vec3(0.0f, -0.1f, 0.0f));
        fixture.wait(60);
        CHECK(worldOf(play.scene(), entity)[3].y < place[3].y - 2.0f);
        CHECK(fixture.hasPass("GBuffer"));
    }
    // Meanwhile nothing has changed in the level, nor after the game.
    CHECK((fixture.editor->document().level() == before));
    CHECK((worldOf(shown.scene(), shown.entity(weight)) == place));
    fixture.editor->stopPlaying();
    CHECK(fixture.editor->play() == nullptr);
    fixture.wait(3);
    CHECK((fixture.editor->document().level() == before));
    CHECK(fixture.editor->document().history().undoName() == step);
    CHECK(shown.generation() == generation);
    CHECK((worldOf(shown.scene(), shown.entity(weight)) == place));
    CHECK((shown.camera().position == camera.position));
    CHECK(shown.camera().yaw == camera.yaw);
    CHECK(shown.camera().verticalFov == camera.verticalFov);
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::Editor: one walks in the level with the keys and the mouse of the game")
{
    PlayFixture fixture;
    CHECK_FALSE(fixture.editor->holdsMouse());
    fixture.pressWithCtrl(Key::P);
    fixture.wait(20);
    PlaySession& play = fixture.play();
    REQUIRE(play.isWalking());
    CHECK(fixture.editor->holdsMouse());
    const Vec3 start = fixture.feet();
    CHECK(std::hypot(start.x, start.z) < 0.01f);
    CHECK(std::abs(start.y) < 0.05f);
    CHECK(play.character()->isOnGround());
    // The eyes are those of who stands there, and look along -Z.
    CHECK(play.scene().camera().position.y > 1.4f);
    CHECK(play.scene().camera().position.y < 1.9f);
    CHECK(std::abs(play.scene().camera().yaw) < 1e-4f);

    fixture.act([&] { fixture.input.onKey(Key::W, true); });
    fixture.wait(60);
    fixture.act([&] { fixture.input.onKey(Key::W, false); });
    CHECK(fixture.feet().z < start.z - 2.0f);
    CHECK(std::abs(fixture.feet().x) < 0.01f);
    // W has not taken a tool, and the camera of the editor has not moved.
    CHECK((fixture.editor->tools().tool() == kay::editor::MoveTool::Translate));

    fixture.act([&] { fixture.input.onMouseMove(0.0f, 0.0f, 200.0f, 0.0f); });
    CHECK(play.scene().camera().yaw < -0.05f);

    // Escape gives the mouse back: the game goes on, without the keys.
    fixture.press(Key::Escape);
    CHECK_FALSE(fixture.editor->holdsMouse());
    fixture.wait(30);
    const Vec3 stopped = fixture.feet();
    const kay::u64 steps = play.clock().stepCount();
    fixture.act([&] { fixture.input.onKey(Key::W, true); });
    fixture.wait(20);
    fixture.act([&] { fixture.input.onKey(Key::W, false); });
    CHECK(glm::distance(fixture.feet(), stopped) < 0.001f);
    CHECK(play.clock().stepCount() > steps);

    // A click in the view takes it again.
    const kay::editor::ViewportPanel& viewport = fixture.editor->viewport();
    const Vec2 center = viewport.origin() + viewport.size() * 0.5f;
    fixture.act([&] { fixture.input.onMouseMove(center.x, center.y, 0.0f, 0.0f); });
    fixture.act([&] { fixture.input.onMouseButton(MouseButton::Left, true); });
    fixture.act([&] { fixture.input.onMouseButton(MouseButton::Left, false); });
    fixture.wait(2);
    CHECK(fixture.editor->holdsMouse());
    CHECK(fixture.editor->selection().isEmpty()); // the click was not for the level

    // The same keys that started the game stop it.
    fixture.pressWithCtrl(Key::P);
    fixture.wait(2);
    CHECK(fixture.editor->play() == nullptr);
    CHECK_FALSE(fixture.editor->holdsMouse());
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::Editor: the game stops and goes on, a step at a time too")
{
    PlayFixture fixture;
    fixture.editor->startPlaying();
    fixture.wait(10);
    PlaySession& play = fixture.play();
    fixture.pressWithCtrl(Key::P, true);
    fixture.wait(2);
    const kay::u64 steps = play.clock().stepCount();
    fixture.wait(10);
    CHECK(play.clock().stepCount() == steps);
    CHECK(fixture.editor->variables().setFromText("game.paused", "on").succeeded); // the same switch
    fixture.wait(2);
    CHECK(play.clock().stepCount() == steps);
    fixture.pressWithCtrl(Key::P, true);
    fixture.wait(10);
    CHECK(play.clock().stepCount() > steps);

    // The next game does not begin paused.
    fixture.pressWithCtrl(Key::P, true);
    fixture.editor->startPlaying();
    fixture.wait(10);
    CHECK(fixture.play().clock().stepCount() > 5);
}

TEST_CASE("editor::Editor: who plays starts where the level says, or where the camera is")
{
    PlayFixture fixture;
    kay::scene::Camera& camera = fixture.editor->levelScene().camera();
    camera.position = Vec3(7.0f, 3.0f, -5.0f);
    camera.yaw = 1.0f;
    fixture.editor->startPlaying();
    CHECK(std::hypot(fixture.feet().x, fixture.feet().z) < 0.01f);
    fixture.editor->preferences().playFromCamera = true;
    fixture.editor->startPlaying();
    CHECK(std::abs(fixture.feet().x - 7.0f) < 0.01f);
    CHECK(std::abs(fixture.feet().z + 5.0f) < 0.01f);
    CHECK(fixture.play().scene().camera().yaw == 1.0f);
}

TEST_CASE("editor::Editor: without a floor the game runs, and the camera flies in it")
{
    PlayFixture fixture(false);
    const kay::scene::Camera before = fixture.editor->levelScene().camera();
    fixture.editor->startPlaying();
    PlaySession& play = fixture.play();
    CHECK_FALSE(play.isWalking());
    CHECK(play.character() == nullptr);
    fixture.wait(3);
    CHECK_FALSE(fixture.editor->holdsMouse());

    const kay::editor::ViewportPanel& viewport = fixture.editor->viewport();
    const Vec2 center = viewport.origin() + viewport.size() * 0.5f;
    const Vec3 start = play.scene().camera().position;
    fixture.act([&] { fixture.input.onMouseMove(center.x, center.y, 0.0f, 0.0f); });
    fixture.act([&] { fixture.input.onMouseButton(MouseButton::Right, true); });
    fixture.act([&] { fixture.input.onKey(Key::W, true); });
    fixture.wait(10);
    CHECK(glm::distance(play.scene().camera().position, start) > 0.1f);
    CHECK(play.clock().stepCount() > 5);
    fixture.editor->stopPlaying();
    CHECK((fixture.editor->levelScene().camera().position == before.position));
}

TEST_CASE("editor::Editor: the level can change while somebody plays, and the game ends with it")
{
    PlayFixture fixture;
    fixture.editor->startPlaying();
    fixture.wait(3);
    // Without the floor, for the next time: who is playing still has it.
    {
        Level level = fixture.editor->document().level();
        const std::array<u32, 1> floor{fixture.node("Floor").id};
        kay::editor::removeNodes(level, floor);
        REQUIRE(fixture.editor->document().change(level, "Delete the floor"));
    }
    fixture.wait(20);
    CHECK(fixture.play().character()->isOnGround());
    // Nor do the models leave while the game draws them.
    {
        Level level = fixture.editor->document().level();
        level.nodes.clear();
        level.models.clear();
        REQUIRE(fixture.editor->document().change(level, "Delete everything"));
    }
    fixture.wait(3);
    CHECK(fixture.editor->library().models().size() == 1);
    fixture.editor->stopPlaying();
    fixture.wait(2);
    CHECK(fixture.editor->library().models().empty());

    fixture.editor->document().undo();
    fixture.editor->document().undo();
    fixture.wait(2);
    fixture.editor->startPlaying();
    fixture.wait(3);
    CHECK(fixture.play().isWalking());
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.editor->play() == nullptr);
    fixture.wait(3);
    CHECK(fixture.present.device->validationMessageCount() == 0);
}
