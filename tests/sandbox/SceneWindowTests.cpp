// SPDX-License-Identifier: MIT
// The sandbox's window "Scene" (sandbox/src/SceneWindow.h, compiled into the tests), drawn in frames of ImGui
// that nothing displays: its buttons are pressed by their ID.
#include <array>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "SceneLights.h"
#include "SceneWindow.h"
#include "ScratchDirectory.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/LightsFile.h"
#include "kay/math/Math.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::assets::LightType;
using kay::import::PlacedLight;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::sandbox::SceneWindow;
using kay::scene::Entity;
using kay::scene::LightSource;
using kay::scene::Scene;
using kay::scene::Transform;

// ImGui without a renderer, with the window "Scene" open.
class WindowFixture
{
public:
    explicit WindowFixture(Scene& scene, std::vector<std::filesystem::path> savePaths = {})
        : m_scene(scene), m_window(saving(std::move(savePaths)))
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
        frame();
        // At its first run the window is only its title bar.
        REQUIRE(window() != nullptr);
        CHECK(window()->Collapsed);
        ImGui::SetWindowCollapsed(SceneWindow::kWindowName, false);
        frame();
        frame();
        CHECK_FALSE(window()->Collapsed);
    }
    ~WindowFixture() { ImGui::DestroyContext(); }
    WindowFixture(const WindowFixture&) = delete;
    WindowFixture& operator=(const WindowFixture&) = delete;

    void frame()
    {
        ImGui::NewFrame();
        m_window.draw(m_scene);
        ImGui::EndFrame();
        m_scene.updateTransforms();
    }

    void press(const char* button)
    {
        ImGui::ActivateItemByID(window()->GetID(button));
        frame();
        frame();
    }

    // Presses the light's line in the list, a child window named after the list.
    void select(Entity light, const char* line)
    {
        std::array<char, 64> name{};
        std::snprintf(name.data(), name.size(), "%s/%08X", SceneWindow::kWindowName,
                      window()->GetID("##lights"));
        ImGuiWindow* const list = ImGui::FindWindowByName(name.data());
        REQUIRE(list != nullptr);
        ImGui::ActivateItemByID(ImHashStr(line, 0, list->GetID(static_cast<int>(light.index()))));
        frame();
        frame();
    }

    // It grows with the controls of the light that is selected.
    [[nodiscard]] f32 contentHeight() const { return window()->ContentSize.y; }

private:
    [[nodiscard]] static std::function<bool(const Scene&)> saving(std::vector<std::filesystem::path> paths)
    {
        if (paths.empty())
        {
            return nullptr;
        }
        return [paths = std::move(paths)](const Scene& saved)
        {
            return kay::sandbox::saveSceneLights(saved, paths);
        };
    }
    [[nodiscard]] static ImGuiWindow* window() { return ImGui::FindWindowByName(SceneWindow::kWindowName); }

    Scene& m_scene;
    SceneWindow m_window;
};

[[nodiscard]] u32 lightCount(const Scene& scene)
{
    return scene.world().store<LightSource>().size();
}

[[nodiscard]] Entity addLight(Scene& scene, const char* name, LightType type, f32 intensity,
                              const std::array<f32, 3>& direction)
{
    PlacedLight light;
    light.light.name = name;
    light.light.type = type;
    light.light.color = {0.9f, 0.123f, 0.001f};
    light.light.intensity = intensity;
    light.light.range = 12.345f;
    light.light.innerConeAngle = 0.21f;
    light.light.outerConeAngle = 0.43f;
    light.position = {1.2345f, -2.3456f, 3.4567f};
    light.direction = direction;
    return kay::sandbox::addLight(scene, light);
}

} // namespace

TEST_CASE("sandbox::SceneWindow: drawing the lights, each in turn, changes none of them")
{
    Scene scene;
    const std::array<Entity, 3> entities = {
        addLight(scene, "Sun", LightType::Directional, 200.5f, {0.3f, -0.9f, 0.1f}),
        addLight(scene, "Bulb", LightType::Point, 63.66f, {0.0f, 0.0f, -1.0f}),
        addLight(scene, "Spot", LightType::Spot, 900.1f, {0.0f, -1.0f, 0.0f})};
    const std::array<const char*, 3> lines = {"Sun  (Directional, 200.5 lx)", "Bulb  (Point, 63.66 cd)",
                                              "Spot  (Spot, 900.1 cd)"};
    const std::vector<PlacedLight> before = kay::sandbox::placedLights(scene);
    std::array<Mat4, 3> transforms{};
    for (u32 i = 0; i < 3; ++i)
    {
        transforms[i] = scene.world().get<Transform>(entities[i])->matrix();
    }

    WindowFixture window(scene);
    std::array<f32, 4> heights = {window.contentHeight(), 0.0f, 0.0f, 0.0f};
    for (u32 i = 0; i < 3; ++i)
    {
        window.select(entities[i], lines[i]);
        heights[i + 1] = window.contentHeight();
    }
    // Every type has controls of its own: none selected, a directional light, a point light, a spot light.
    CHECK(heights[0] < heights[2]);
    CHECK(heights[2] < heights[1]);
    CHECK(heights[1] < heights[3]);
    // Nothing to save into: the button is off.
    window.press("Save lights");

    const std::vector<PlacedLight> after = kay::sandbox::placedLights(scene);
    REQUIRE(after.size() == 3);
    for (u32 i = 0; i < 3; ++i)
    {
        CAPTURE(i);
        CHECK(after[i].light.name == before[i].light.name);
        CHECK((after[i].light.type == before[i].light.type));
        CHECK(after[i].light.color == before[i].light.color);
        CHECK(after[i].light.intensity == before[i].light.intensity);
        CHECK(after[i].light.range == before[i].light.range);
        CHECK(after[i].light.innerConeAngle == before[i].light.innerConeAngle);
        CHECK(after[i].light.outerConeAngle == before[i].light.outerConeAngle);
        CHECK((scene.world().get<Transform>(entities[i])->matrix() == transforms[i]));
    }
}

TEST_CASE("sandbox::SceneWindow: lights are added where the camera is, moved, deleted and saved")
{
    const kay::tests::ScratchDirectory scratch("kay-scene-window");
    const std::filesystem::path file = scratch.path() / "room.lights.gltf";
    Scene scene;
    scene.camera().position = Vec3(1.0f, 1.5f, 2.0f);
    scene.camera().lookAt(Vec3(0.0f, 0.0f, 0.0f));
    const Entity sun = addLight(scene, "Light 1", LightType::Directional, 200.0f, {0.0f, -1.0f, 0.0f});
    WindowFixture window(scene, {file});

    // No light is selected yet: there is nothing to delete.
    window.press("Delete");
    REQUIRE(lightCount(scene) == 1);

    // A light bulb of 800 lumen, with the first free name, selected at once.
    window.press("Add light");
    REQUIRE(lightCount(scene) == 2);
    std::vector<PlacedLight> lights = kay::sandbox::placedLights(scene);
    CHECK(lights[1].light.name == "Light 2");
    CHECK((lights[1].light.type == LightType::Point));
    CHECK(lights[1].light.intensity * 4.0f * kay::math::kPi == doctest::Approx(800.0f));
    CHECK(lights[1].position == std::array<f32, 3>{1.0f, 1.5f, 2.0f});
    const Vec3 forward = scene.camera().forward();
    CHECK(lights[1].direction[1] == doctest::Approx(forward.y));

    // The camera goes elsewhere and looks elsewhere, and the light follows when it is told to.
    scene.camera().position = Vec3(-3.0f, 1.0f, 0.5f);
    scene.camera().lookAt(Vec3(-4.0f, 3.0f, 2.5f));
    window.frame();
    CHECK(kay::sandbox::placedLights(scene)[1].position == std::array<f32, 3>{1.0f, 1.5f, 2.0f});
    window.press("Move to the camera");
    lights = kay::sandbox::placedLights(scene);
    CHECK(lights[1].position == std::array<f32, 3>{-3.0f, 1.0f, 0.5f});
    const Vec3 turned = scene.camera().forward();
    CHECK(lights[1].direction[0] == doctest::Approx(turned.x));
    CHECK(lights[1].direction[1] == doctest::Approx(turned.y));
    CHECK(lights[1].direction[2] == doctest::Approx(turned.z));

    window.press("Save lights");
    const std::optional<kay::assets::SceneAsset> saved = kay::import::loadGltf(file);
    REQUIRE(saved.has_value());
    REQUIRE(saved->lights.size() == 2);
    CHECK(saved->lights[1].name == "Light 2");
    CHECK(saved->nodes[1].worldTransform[12] == -3.0f);

    // The other light, chosen from the list, goes away with its entity.
    window.select(sun, "Light 1  (Directional, 200 lx)");
    window.press("Delete");
    REQUIRE(lightCount(scene) == 1);
    CHECK(scene.world().entityCount() == 2); // the light and the camera
    CHECK_FALSE(scene.world().isAlive(sun));
    CHECK(kay::sandbox::placedLights(scene)[0].light.name == "Light 2");
    // Nothing is selected any more, and its name is free again.
    window.press("Delete");
    REQUIRE(lightCount(scene) == 1);
    window.press("Add light");
    REQUIRE(lightCount(scene) == 2);
    lights = kay::sandbox::placedLights(scene);
    CHECK((lights[0].light.name == "Light 1" || lights[1].light.name == "Light 1"));
}

TEST_CASE("sandbox::SceneWindow: a light that is part of something moves in its place and leaves it")
{
    Scene scene;
    scene.camera().position = Vec3(-3.0f, 1.0f, 0.5f);
    scene.camera().lookAt(Vec3(-4.0f, 1.0f, 0.5f));
    // A lamp, with a mesh and a light, on a table that is turned and twice as large.
    kay::scene::EntityDesc desc;
    desc.name = "Table";
    desc.transform = glm::scale(
        glm::rotate(glm::translate(Mat4(1.0f), Vec3(1.0f, 0.0f, 2.0f)), 0.5f, Vec3(0.0f, 1.0f, 0.0f)),
        Vec3(2.0f));
    const Entity table = scene.createEntity(desc);
    desc.name = "Lamp";
    desc.parent = table;
    desc.transform = glm::translate(Mat4(1.0f), Vec3(0.0f, 1.0f, 0.0f));
    const Entity lamp = scene.createEntity(desc);
    scene.world().add<kay::scene::MeshInstance>(lamp, kay::scene::MeshInstance(0));
    kay::assets::Light light;
    light.name = "Lamp";
    light.type = LightType::Point;
    light.intensity = 64.0f;
    scene.world().add<LightSource>(lamp, LightSource{light});
    scene.updateTransforms();
    WindowFixture window(scene);

    window.select(lamp, "Lamp  (Point, 64 cd)");
    window.press("Move to the camera");
    const PlacedLight placed = kay::sandbox::placedLights(scene).at(0);
    CHECK(placed.position[0] == doctest::Approx(-3.0f));
    CHECK(placed.position[1] == doctest::Approx(1.0f));
    CHECK(placed.position[2] == doctest::Approx(0.5f));
    CHECK((scene.world().parent(lamp) == table));

    window.press("Delete");
    CHECK(lightCount(scene) == 0);
    CHECK(scene.world().isAlive(lamp));
    CHECK(scene.world().has<kay::scene::MeshInstance>(lamp));
}

TEST_CASE("sandbox::SceneWindow: the box of a spot light makes it cast the shadow, and only it")
{
    Scene scene;
    const Entity first = addLight(scene, "First", LightType::Spot, 900.0f, {0.0f, -1.0f, 0.0f});
    const Entity second = addLight(scene, "Second", LightType::Spot, 400.0f, {0.0f, -1.0f, 0.0f});
    const Entity bulb = addLight(scene, "Bulb", LightType::Point, 64.0f, {0.0f, 0.0f, -1.0f});
    WindowFixture window(scene);
    const auto shadows = [&]
    {
        const auto casts = [&scene](Entity light)
        {
            return scene.world().get<LightSource>(light)->light.castsShadow;
        };
        return std::array<bool, 3>{casts(first), casts(second), casts(bulb)};
    };
    REQUIRE((shadows() == std::array<bool, 3>{false, false, false}));

    window.select(first, "First  (Spot, 900 cd)");
    window.press("Casts the shadow");
    CHECK((shadows() == std::array<bool, 3>{true, false, false}));
    // Choosing another one lets the first go.
    window.select(second, "Second  (Spot, 400 cd)");
    window.press("Casts the shadow");
    CHECK((shadows() == std::array<bool, 3>{false, true, false}));
    window.press("Casts the shadow");
    CHECK((shadows() == std::array<bool, 3>{false, false, false}));
    // A point light has no such box.
    window.select(bulb, "Bulb  (Point, 64 cd)");
    window.press("Casts the shadow");
    CHECK((shadows() == std::array<bool, 3>{false, false, false}));
}

TEST_CASE("sandbox::SceneWindow: the section of the entities counts those of each component")
{
    Scene scene;
    static_cast<void>(addLight(scene, "Bulb", LightType::Point, 64.0f, {0.0f, 0.0f, -1.0f}));
    WindowFixture window(scene);
    const f32 closed = window.contentHeight();
    window.press("Entities and components");
    // A line for the entities, and one for each type of component.
    u32 types = 0;
    scene.world().forEachComponentType([&types](const kay::scene::ComponentStoreBase&) { ++types; });
    const f32 line = ImGui::GetTextLineHeight();
    CHECK(types >= 7);
    CHECK(window.contentHeight() > closed + line * static_cast<f32>(types + 1));
}
