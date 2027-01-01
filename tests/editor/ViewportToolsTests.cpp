// SPDX-License-Identifier: MIT
#include <limits>
#include <optional>

#include <doctest/doctest.h>

#include "Markers.h"
#include "ViewportTools.h"
#include "editor/EditorFixture.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::editor::MoveTool;
using kay::editor::Selection;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::MouseButton;
using kay::scene::LevelNode;

// An editor in a window that has room for a 3D view, with the level of the tests open, and somebody who uses
// it.
struct ToolsFixture : kay::tests::EditorFixture
{
    Input input;

    ToolsFixture()
    {
        present.window->setSize(1280, 720);
        REQUIRE(editor->openLevel(levelPath()));
        frames(5); // the windows find their places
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

    void point(const Vec2& at)
    {
        act([&] { input.onMouseMove(at.x, at.y, 0.0f, 0.0f); });
    }

    void press(Key key)
    {
        act([&] { input.onKey(key, true); });
        act([&] { input.onKey(key, false); });
    }

    // The answer of the GPU comes a few frames later.
    void click(const Vec2& at, bool withCtrl = false)
    {
        act([&] { input.onKey(Key::LeftCtrl, withCtrl); });
        point(at);
        act([&] { input.onMouseButton(MouseButton::Left, true); });
        act([&] { input.onMouseButton(MouseButton::Left, false); });
        act([&] { input.onKey(Key::LeftCtrl, false); });
        wait(4);
    }

    [[nodiscard]] const LevelNode& node(std::string_view name) const
    {
        const auto& nodes = editor->document().level().nodes;
        const auto found = std::ranges::find(nodes, name, &LevelNode::name);
        REQUIRE(found != nodes.end());
        return *found;
    }

    [[nodiscard]] Mat4 worldOf(const LevelNode& of) const
    {
        const auto& level = editor->document().level();
        return kay::editor::worldMatrix(level, *kay::scene::findNode(level, of.id));
    }

    // Where the image shows a point of the world, for the pointer.
    [[nodiscard]] Vec2 onScreen(const Vec3& at) const
    {
        const kay::editor::ViewportPanel& viewport = editor->viewport();
        const kay::scene::Camera& camera = editor->levelScene().camera();
        const Mat4 projection = camera.projectionMatrix(viewport.size().x / viewport.size().y);
        const Vec4 clip = projection * camera.viewMatrix() * Vec4(at, 1.0f);
        REQUIRE(clip.w > 0.0f);
        const Vec2 half(0.5f + 0.5f * clip.x / clip.w, 0.5f - 0.5f * clip.y / clip.w);
        return viewport.origin() + half * viewport.size();
    }

    // `offset` from a point, towards it.
    void look(const Vec3& target, const Vec3& offset)
    {
        kay::scene::Camera& camera = editor->levelScene().camera();
        camera.position = target + offset;
        camera.lookAt(target);
        wait(2);
    }

    // In front of the faces of the two meshes of the level, a panel and a small triangle, and of a light.
    Vec3 lookAtPanel()
    {
        const Vec3 center = Vec3(worldOf(node("PanelNode"))[3]);
        look(center, Vec3(8.0f, 1.0f, 1.0f));
        return center;
    }
    Vec3 lookAtWedge()
    {
        const Vec3 inside = Vec3(worldOf(node("WedgeNode")) * Vec4(0.25f, 0.0f, -0.25f, 1.0f));
        look(inside, Vec3(0.5f, 2.0f, 0.5f));
        return inside;
    }
    Vec3 lookAtLamp()
    {
        const Vec3 center = Vec3(worldOf(node("Lamp"))[3]);
        look(center, Vec3(0.0f, 0.5f, 4.0f));
        return center;
    }
};

// A way that no node has.
constexpr f32 kPixels = 60.0f;

[[nodiscard]] bool isNear(const Vec3& a, const Vec3& b, f32 tolerance = 1e-4f)
{
    return glm::length(a - b) < tolerance;
}

} // namespace

TEST_CASE("editor::ViewportTools: a click chooses what the image shows there")
{
    ToolsFixture fixture;
    Selection& selection = fixture.editor->selection();
    const u32 panel = fixture.node("PanelNode").id;
    const u32 wedge = fixture.node("WedgeNode").id;
    const u32 lamp = fixture.node("Lamp").id;
    fixture.click(fixture.onScreen(fixture.lookAtPanel()));
    CHECK(selection.active() == panel);
    fixture.click(fixture.onScreen(fixture.lookAtWedge()));
    CHECK(selection.active() == wedge);
    CHECK(selection.nodes().size() == 1);
    // A light has no mesh: its marker is what one clicks.
    fixture.click(fixture.onScreen(fixture.lookAtLamp()));
    CHECK(selection.active() == lamp);

    // With Ctrl one adds, and takes away.
    fixture.click(fixture.onScreen(fixture.lookAtPanel()), true);
    CHECK(selection.nodes().size() == 2);
    CHECK(selection.active() == panel);
    fixture.click(fixture.onScreen(fixture.lookAtLamp()), true);
    CHECK(selection.nodes().size() == 1);
    CHECK_FALSE(selection.contains(lamp));

    // The sky: with Ctrl nothing changes, without it nothing is chosen any more.
    fixture.look(Vec3(0.0f, 500.0f, 0.0f), Vec3(0.0f, -1.0f, 3.0f));
    const Vec2 sky = fixture.editor->viewport().origin() + 0.7f * fixture.editor->viewport().size();
    fixture.click(sky, true);
    CHECK(selection.active() == panel);
    fixture.click(sky);
    CHECK(selection.isEmpty());
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::ViewportTools: dragging the gizmo moves what is chosen")
{
    ToolsFixture fixture;
    const kay::scene::Level before = fixture.editor->document().level();
    const u32 lamp = fixture.node("Lamp").id;
    const Vec3 center = fixture.lookAtLamp();
    fixture.editor->selection().set(lamp);
    fixture.wait(2);
    // By the middle of the gizmo it follows the pointer, on a plane in front of the camera.
    const Vec2 start = fixture.onScreen(center);
    fixture.point(start);
    fixture.act([&] { fixture.input.onMouseButton(MouseButton::Left, true); });
    fixture.point(start + Vec2(0.5f * kPixels, 0.0f));
    fixture.point(start + Vec2(kPixels, 0.0f));
    fixture.act([&] { fixture.input.onMouseButton(MouseButton::Left, false); });
    fixture.wait(4);

    const Vec3 moved = Vec3(fixture.worldOf(fixture.node("Lamp"))[3]);
    CHECK_FALSE(isNear(moved, center, 0.1f));
    CHECK(glm::length(fixture.onScreen(moved) - (start + Vec2(kPixels, 0.0f))) < 2.0f);
    // It is the same node that is chosen: the click was for the gizmo.
    CHECK(fixture.editor->selection().active() == lamp);
    // Nothing else has changed, and the scene has followed.
    kay::scene::Level expected = before;
    LevelNode& node = expected.nodes[*kay::scene::findNode(expected, lamp)];
    node.position = fixture.node("Lamp").position;
    CHECK((fixture.editor->document().level() == expected));
    const kay::editor::LevelScene& scene = fixture.editor->levelScene();
    const auto* const place = scene.scene().world().get<kay::scene::WorldTransform>(scene.entity(lamp));
    REQUIRE(place != nullptr);
    CHECK(isNear(Vec3(place->matrix()[3]), moved));
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::ViewportTools: the keys take the tools, and F goes to what is chosen")
{
    ToolsFixture fixture;
    Selection& selection = fixture.editor->selection();
    const kay::editor::ViewportTools& tools = fixture.editor->tools();
    CHECK(tools.tool() == MoveTool::Translate);
    fixture.press(Key::E);
    CHECK(tools.tool() == MoveTool::Rotate);
    fixture.press(Key::R);
    CHECK(tools.tool() == MoveTool::Scale);
    fixture.press(Key::W);
    CHECK(tools.tool() == MoveTool::Translate);

    const Vec3 center = fixture.lookAtPanel();
    const Vec3 before = fixture.editor->levelScene().camera().position;
    fixture.press(Key::F); // nothing is chosen
    CHECK((fixture.editor->levelScene().camera().position == before));
    fixture.look(center, Vec3(400.0f, 30.0f, 10.0f));
    selection.set(fixture.node("PanelNode").id);
    fixture.press(Key::F);
    const f32 distance = glm::length(fixture.editor->levelScene().camera().position - center);
    CHECK(distance > 2.0f);
    CHECK(distance < 20.0f);
    fixture.press(Key::Escape);
    CHECK(selection.isEmpty());
}

TEST_CASE("editor::findMarker: the nearest marker on the way, unless a mesh hides it")
{
    const ToolsFixture fixture;
    const kay::scene::Level& level = fixture.editor->document().level();
    const kay::editor::LevelScene& scene = fixture.editor->levelScene();
    const LevelNode& lamp = fixture.node("Lamp");
    const Vec3 center = Vec3(fixture.worldOf(lamp)[3]);
    const kay::editor::Ray ray{center + Vec3(0.05f, 0.0f, 5.0f), Vec3(0.0f, 0.0f, -1.0f)};
    const f32 far = std::numeric_limits<f32>::infinity();
    CHECK((findMarker(level, scene, ray, 0.0f, far) == std::optional<u32>(lamp.id)));
    CHECK_FALSE(findMarker(level, scene, ray, 0.0f, 4.0f).has_value());
    // A lamp inside its bulb: the glass is a little nearer.
    CHECK((findMarker(level, scene, ray, 0.0f, 4.95f) == std::optional<u32>(lamp.id)));
    // Beside it, and it is found only when it is so far that it would be too small to click.
    const kay::editor::Ray beside{center + Vec3(0.2f, 0.0f, 5.0f), Vec3(0.0f, 0.0f, -1.0f)};
    CHECK_FALSE(findMarker(level, scene, beside, 0.001f, far).has_value());
    CHECK((findMarker(level, scene, beside, 0.01f, far) == std::optional<u32>(lamp.id)));
    // Behind.
    const kay::editor::Ray away{center + Vec3(0.0f, 0.0f, 5.0f), Vec3(0.0f, 0.0f, 1.0f)};
    CHECK_FALSE(findMarker(level, scene, away, 0.0f, far).has_value());
}
