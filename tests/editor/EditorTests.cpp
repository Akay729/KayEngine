// SPDX-License-Identifier: MIT
#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h> // to take a widget by its id

#include "LevelEdits.h"
#include "MeshPicker.h"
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
using kay::math::Vec3;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::MouseButton;
using kay::scene::LevelNode;
using kay::tests::EditorFixture;

} // namespace

TEST_CASE("editor::Editor: it draws a level in the viewport and saves it as it was")
{
    EditorFixture fixture;
    fixture.frames(3); // the empty level of the start
    CHECK(fixture.editor->viewport().isVisible());
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.editor->title() == "scene - KayEngine Editor");
    const kay::scene::Level& level = fixture.editor->document().level();
    REQUIRE(level.nodes.size() == 5);
    fixture.frames(3);
    CHECK(fixture.hasPass("GBuffer"));
    CHECK(fixture.hasPass("Tonemap"));
    CHECK(fixture.hasPass("ImGui"));

    // The scene has what the level has.
    u32 meshes = 0;
    u32 lights = 0;
    for (const LevelNode& node : level.nodes)
    {
        CAPTURE(node.name);
        const kay::scene::Entity entity = fixture.editor->levelScene().entity(node.id);
        const kay::scene::World& world = fixture.editor->levelScene().scene().world();
        REQUIRE(world.isAlive(entity));
        CHECK(world.get<kay::scene::Name>(entity)->text == node.name);
        CHECK((world.get<kay::scene::MeshInstance>(entity) != nullptr) == node.mesh.isValid());
        CHECK((world.get<kay::scene::LightSource>(entity) != nullptr) == node.light.has_value());
        meshes += node.mesh.isValid() ? 1U : 0U;
        lights += node.light ? 1U : 0U;
    }
    CHECK(meshes > 0);
    CHECK(lights > 0);
    CHECK_FALSE(fixture.editor->levelScene().bounds().isEmpty());

    const std::filesystem::path copy = fixture.scratch.path() / "levels" / "copy.level.json";
    REQUIRE(fixture.editor->saveLevelAs(copy));
    CHECK((kay::readBinaryFile(copy) == kay::readBinaryFile(fixture.levelPath())));
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::Editor: the image of the viewport follows the size of its window")
{
    EditorFixture fixture;
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    fixture.frames(2);
    const Extent2D first = fixture.editor->viewport().imageSize();
    CHECK(first.width > 0);
    CHECK(first.height > 0);
    CHECK(first.width < kay::tests::kWindowWidth);
    for (const u32 step : {1U, 2U, 3U})
    {
        fixture.present.window->setSize(kay::tests::kWindowWidth + 100 * step,
                                        kay::tests::kWindowHeight + 50 * step);
        fixture.frames(3);
        const Extent2D size = fixture.editor->viewport().imageSize();
        CHECK(size.width > first.width);
        CHECK(size.height > first.height);
    }
    fixture.present.window->setSize(kay::tests::kWindowWidth, kay::tests::kWindowHeight);
    fixture.frames(3);
    CHECK((fixture.editor->viewport().imageSize() == first));
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::Editor: the right button in the viewport moves the camera")
{
    EditorFixture fixture;
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    fixture.frames(2);
    const kay::editor::ViewportPanel& viewport = fixture.editor->viewport();
    const kay::math::Vec2 center = viewport.origin() + viewport.size() * 0.5f;
    const kay::scene::Camera before = fixture.editor->levelScene().camera();

    Input input;
    const auto frame = [&fixture, &input](auto&& fill)
    {
        input.beginFrame();
        fill();
        fixture.frame(&input);
    };
    // W alone is not for the camera.
    frame([&] { input.onMouseMove(center.x, center.y, 0.0f, 0.0f); });
    frame([&] { input.onKey(Key::W, true); });
    frame([] {});
    CHECK((fixture.editor->levelScene().camera().position == before.position));

    frame([&] { input.onMouseButton(MouseButton::Right, true); });
    for (int i = 0; i < 5; ++i)
    {
        frame([&] { input.onMouseMove(center.x, center.y, 10.0f, 0.0f); });
    }
    CHECK(fixture.editor->levelScene().camera().yaw < before.yaw);
    CHECK_FALSE((fixture.editor->levelScene().camera().position == before.position));

    // The button goes up, and the camera stops.
    frame([&] { input.onMouseButton(MouseButton::Right, false); });
    frame([] {});
    const Vec3 stopped = fixture.editor->levelScene().camera().position;
    frame([&] { input.onMouseMove(center.x, center.y, 10.0f, 0.0f); });
    CHECK((fixture.editor->levelScene().camera().position == stopped));
}

TEST_CASE("editor::Editor: a level can change the variables while it is open")
{
    EditorFixture fixture;
    kay::scene::Level level;
    level.settings.push_back({"r.ambientLuminance", "3.5"});
    level.settings.push_back({"r.emissiveScale", "7"});
    const std::optional<std::string> text = kay::scene::levelToText(level);
    REQUIRE(text.has_value());
    const std::filesystem::path path = fixture.scratch.path() / "levels" / "dark.level.json";
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(*text))));

    const kay::render::RenderSettings before = fixture.editor->settings();
    REQUIRE(fixture.editor->openLevel(path));
    CHECK(fixture.editor->settings().ambientLuminance == doctest::Approx(3.5));
    CHECK(fixture.editor->settings().emissiveScale == doctest::Approx(7.0));
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.editor->settings().ambientLuminance == before.ambientLuminance);
    // That of a model whose materials emit a light measured in cd/m2, as the one of this level.
    CHECK(fixture.editor->library().givesLuminances());
    CHECK(fixture.editor->settings().emissiveScale == 1.0f);
}

TEST_CASE("editor::Editor: a level whose models are not cooked opens without them")
{
    EditorFixture fixture;
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    fixture.frame();
    std::error_code error;
    std::filesystem::remove_all(fixture.scratch.path() / kay::assets::kCookedFolder, error);
    // Another level first, or the models would still be there.
    fixture.editor->newLevel();
    CHECK(fixture.editor->library().models().empty());
    kay::scene::Level level;
    level.models.push_back({kay::Guid{7, 7}, "scenes/nothing.glb"});
    LevelNode& node = level.nodes.emplace_back();
    node.id = 1;
    node.name = "Ghost";
    node.mesh = kay::Guid{8, 8};
    const std::optional<std::string> text = kay::scene::levelToText(level);
    REQUIRE(text.has_value());
    const std::filesystem::path path = fixture.scratch.path() / "levels" / "ghost.level.json";
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(*text))));
    REQUIRE(fixture.editor->openLevel(path));
    fixture.frames(2);
    CHECK(fixture.editor->library().find(kay::Guid{8, 8}) == nullptr);
    CHECK(fixture.editor->levelScene().bounds().isEmpty());
    REQUIRE(fixture.editor->saveLevel());
    CHECK(kay::readTextFile(path) == text);
}

TEST_CASE("editor::Editor: it remembers the level that was open last")
{
    EditorFixture fixture(true);
    CHECK_FALSE(fixture.editor->openLastLevel());
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    fixture.editor.reset();
    fixture.editor = fixture.makeEditor(true);
    REQUIRE(fixture.editor != nullptr);
    CHECK(fixture.editor->openLastLevel());
    CHECK(fixture.editor->document().file() == fixture.levelPath());
}

TEST_CASE("editor::EditorPreferences: what is written is read again")
{
    const kay::tests::EditorContent content;
    kay::editor::EditorPreferences preferences;
    preferences.lastLevel = "/levels/room.level.json";
    preferences.gizmo.snap = true;
    preferences.gizmo.rotateStep = 5.0f;
    preferences.markers = false;
    preferences.probes = true;
    preferences.reflections = true;
    preferences.bakeQuality = kay::editor::BakeQuality::Final;
    CHECK((kay::editor::loadPreferences(content.files, "user:/editor.json") ==
           kay::editor::EditorPreferences{}));
    REQUIRE(kay::editor::savePreferences(content.files, "user:/editor.json", preferences));
    CHECK((kay::editor::loadPreferences(content.files, "user:/editor.json") == preferences));
}

namespace
{

// Somebody who edits the level of the tests.
struct EditingFixture : EditorFixture
{
    Input input;

    EditingFixture()
    {
        REQUIRE(editor->openLevel(levelPath()));
        frames(4);
    }

    void act(const std::function<void()>& fill = {})
    {
        input.beginFrame();
        if (fill)
        {
            fill();
        }
        frame(&input);
    }
    void press(Key key, bool withCtrl = false)
    {
        act([&] { input.onKey(Key::LeftCtrl, withCtrl); });
        act([&] { input.onKey(key, true); });
        act([&] { input.onKey(key, false); });
        act([&] { input.onKey(Key::LeftCtrl, false); });
        act();
    }
    // As the keyboard does, in the question about what is not saved.
    void answer(const char* button)
    {
        const ImGuiWindow* const question = ImGui::FindWindowByName("Unsaved changes");
        REQUIRE(question != nullptr);
        ImGui::ActivateItemByID(ImHashStr(button, 0, question->ID));
        frames(3);
    }
    [[nodiscard]] static bool isAsking()
    {
        const ImGuiWindow* const question = ImGui::FindWindowByName("Unsaved changes");
        return question != nullptr && question->Active;
    }
    [[nodiscard]] const kay::scene::Level& level() const { return editor->document().level(); }
    [[nodiscard]] u32 find(std::string_view name) const
    {
        const auto found = std::ranges::find(level().nodes, name, &LevelNode::name);
        return found != level().nodes.end() ? found->id : 0;
    }
};

} // namespace

TEST_CASE("editor::Editor: what the keys do to the nodes can be taken back")
{
    EditingFixture fixture;
    const kay::scene::Level original = fixture.level();
    CHECK(fixture.editor->title() == "scene - KayEngine Editor");
    fixture.editor->selection().set(fixture.find("Root"));
    fixture.press(Key::Delete);
    CHECK(fixture.find("Root") == 0);
    CHECK(fixture.find("Lamp") == 0); // it was below
    CHECK(fixture.editor->selection().isEmpty());
    CHECK(fixture.editor->title() == "scene* - KayEngine Editor");
    CHECK(fixture.editor->document().history().undoName() == "Delete Root");

    fixture.press(Key::Z, true);
    CHECK((fixture.level() == original));
    CHECK(fixture.editor->title() == "scene - KayEngine Editor");
    fixture.press(Key::Y, true);
    CHECK(fixture.find("Root") == 0);
    fixture.press(Key::Z, true);

    const u32 wedge = fixture.find("WedgeNode");
    REQUIRE(wedge != 0);
    fixture.editor->selection().set(wedge);
    fixture.press(Key::D, true);
    CHECK(fixture.level().nodes.size() == original.nodes.size() + 1);
    const u32 copy = fixture.editor->selection().active();
    CHECK(copy != wedge);
    // The copy is drawn.
    const kay::editor::LevelScene& scene = fixture.editor->levelScene();
    CHECK(scene.scene().world().get<kay::scene::MeshInstance>(scene.entity(copy)) != nullptr);
    fixture.press(Key::Z, true);
    CHECK((fixture.level() == original));
    CHECK(fixture.editor->selection().isEmpty());
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::Editor: who leaves is asked about what is not saved")
{
    EditingFixture fixture;
    const auto change = [&fixture](const char* name)
    {
        kay::scene::Level next = fixture.level();
        next.nodes[0].name = name;
        REQUIRE(fixture.editor->document().change(next, "Change the name"));
    };
    change("first");
    fixture.present.window->requestClose();
    fixture.frames(3);
    CHECK_FALSE(fixture.present.window->shouldClose());
    CHECK_FALSE(fixture.editor->wantsToQuit());
    REQUIRE(EditingFixture::isAsking());
    fixture.answer("Cancel");
    CHECK_FALSE(EditingFixture::isAsking());
    CHECK_FALSE(fixture.editor->wantsToQuit());
    CHECK(fixture.level().nodes[0].name == "first");

    // A new level, and this one is saved first.
    fixture.press(Key::N, true);
    REQUIRE(EditingFixture::isAsking());
    fixture.answer("Save");
    CHECK(fixture.level().nodes.empty());
    CHECK_FALSE(fixture.editor->document().hasFile());
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.level().nodes[0].name == "first");

    change("second");
    fixture.present.window->requestClose();
    fixture.frames(3);
    fixture.answer("Don't save");
    CHECK(fixture.editor->wantsToQuit());
    const std::optional<std::string> text = kay::readTextFile(fixture.levelPath());
    REQUIRE(text.has_value());
    CHECK(text->find("second") == std::string::npos);
}

TEST_CASE("editor::Editor: nothing is asked when there is nothing to lose")
{
    EditingFixture fixture;
    fixture.present.window->requestClose();
    fixture.frame();
    CHECK(fixture.editor->wantsToQuit());
}

TEST_CASE("editor::InspectorPanel: a field of the active node is a step of the document")
{
    EditingFixture fixture;
    const kay::scene::Level original = fixture.level();
    const u32 wedge = fixture.find("WedgeNode");
    fixture.editor->selection().set(wedge);
    fixture.frames(3);
    const ImGuiWindow* const inspector = ImGui::FindWindowByName("Inspector");
    REQUIRE(inspector != nullptr);
    const int id = static_cast<int>(wedge);
    const ImGuiID node = ImHashData(&id, sizeof(id), inspector->ID);
    const auto activate = [&fixture](ImGuiID item)
    {
        ImGui::ActivateItemByID(item);
        fixture.frames(3);
    };
    activate(ImHashStr("##value", 0, ImHashStr("start", 0, node)));
    const auto index = *kay::scene::findNode(fixture.level(), wedge);
    CHECK(fixture.level().nodes[index].start);
    CHECK(fixture.editor->document().history().undoName() == "Change start of WedgeNode");
    // A light that one can see, and not the 1 cd of a new object.
    activate(ImHashStr("Has a light", 0, ImHashStr("light", 0, node)));
    REQUIRE(fixture.level().nodes[index].light.has_value());
    CHECK(fixture.level().nodes[index].light->intensity > 10.0f);
    fixture.frames(2);
    const kay::editor::LevelScene& scene = fixture.editor->levelScene();
    CHECK(scene.scene().world().get<kay::scene::LightSource>(scene.entity(wedge)) != nullptr);
    fixture.press(Key::Z, true);
    fixture.press(Key::Z, true);
    CHECK((fixture.level() == original));
}

TEST_CASE("editor::MeshCatalog: the meshes that kay-cook has made, with the model they come from")
{
    EditingFixture fixture;
    kay::editor::MeshCatalog catalog(fixture.files, "content:/.cooked");
    CHECK(catalog.meshes().empty());
    catalog.refresh();
    REQUIRE(catalog.meshes().size() == 2);
    const LevelNode& wedge =
        fixture.level().nodes[*kay::scene::findNode(fixture.level(), fixture.find("WedgeNode"))];
    const kay::editor::CatalogMesh* const mesh = catalog.find(wedge.mesh);
    REQUIRE(mesh != nullptr);
    CHECK(mesh->name == "Wedge");
    CHECK((mesh->model == fixture.level().models.front()));
    CHECK_FALSE(mesh->bounds.isEmpty());
    CHECK(catalog.find(kay::Guid{5, 5}) == nullptr);

    // In an empty level: its model comes with it, and it is drawn.
    fixture.editor->newLevel();
    fixture.frames(2);
    kay::scene::Level next = fixture.level();
    kay::editor::addModel(next, mesh->model);
    LevelNode node;
    node.mesh = mesh->guid;
    const u32 id = kay::editor::addNode(next, node);
    REQUIRE(fixture.editor->document().change(next, "Add Wedge"));
    fixture.frames(3);
    const kay::editor::LevelScene& scene = fixture.editor->levelScene();
    CHECK(scene.scene().world().get<kay::scene::MeshInstance>(scene.entity(id)) != nullptr);
    CHECK(fixture.present.device->validationMessageCount() == 0);
}
