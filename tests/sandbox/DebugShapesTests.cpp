// SPDX-License-Identifier: MIT
// The shapes that the sandbox draws with the debug drawing (sandbox/src/DebugShapes.h): the list of
// --debug-draw, the lights of a scene, and the boxes of the parts colored by the frustum of the culling.
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "DebugShapes.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::DebugDraw;
using kay::render::DebugLine;
using kay::sandbox::DebugShapes;

// Adds a light to `scene`, at `position`, shining along -Z.
void addLight(kay::scene::Scene& scene, const char* name, kay::assets::LightType type, const Vec3& position,
              f32 range = 0.0f)
{
    kay::scene::NodeDesc desc;
    desc.name = name;
    desc.localTransform = glm::translate(Mat4(1.0f), position);
    const kay::scene::NodeHandle node = scene.createNode(desc);
    kay::assets::Light light;
    light.name = name;
    light.type = type;
    light.range = range;
    static_cast<void>(scene.createLight(node, light));
}

} // namespace

TEST_CASE("sandbox::parseDebugShapes reads the list of --debug-draw")
{
    CHECK(kay::sandbox::parseDebugShapes("boxes") == DebugShapes{true, false, false});
    CHECK(kay::sandbox::parseDebugShapes("lights,culling") == DebugShapes{false, true, true});
    CHECK(kay::sandbox::parseDebugShapes("boxes,lights,boxes") == DebugShapes{true, false, true});
    CHECK(kay::sandbox::parseDebugShapes("all") == DebugShapes{true, true, true});
    for (const char* wrong : {"", "box", "boxes,", ",lights", "boxes,,lights", "Lights", "boxes lights"})
    {
        CAPTURE(wrong);
        CHECK_FALSE(kay::sandbox::parseDebugShapes(wrong).has_value());
    }
}

TEST_CASE("sandbox::addLightShapes draws every light with its shape and its name")
{
    kay::scene::Scene scene;
    addLight(scene, "Lamp", kay::assets::LightType::Point, Vec3(1.0f, 2.0f, 3.0f));
    addLight(scene, "Bulb", kay::assets::LightType::Point, Vec3(0.0f), 2.0f);
    addLight(scene, "Spot", kay::assets::LightType::Spot, Vec3(0.0f, 3.0f, 0.0f));
    addLight(scene, "Sun", kay::assets::LightType::Directional, Vec3(0.0f, 10.0f, 0.0f));
    scene.updateTransforms();
    DebugDraw draw;
    kay::sandbox::addLightShapes(draw, scene);
    draw.beginFrame(0.0f);
    // A small sphere for each point or spot light, the sphere of the range when there is one, the cone of the
    // spot, the arrow of the directional light.
    CHECK(draw.lines().size() == 96u + 2u * 96u + (96u + 40u) + 5u);
    REQUIRE(draw.labels().size() == 4u);
    std::vector<std::string> names;
    for (const kay::render::DebugLabel& label : draw.labels())
    {
        names.push_back(label.text);
    }
    CHECK(names == std::vector<std::string>{"Lamp", "Bulb", "Spot", "Sun"});
    CHECK(draw.labels()[0].position == Vec3(1.0f, 2.0f, 3.0f));
    // The arrow of the directional light points along -Z, the direction it shines.
    const DebugLine& arrow = draw.lines()[draw.lines().size() - 5];
    CHECK(glm::length(arrow.to - arrow.from - Vec3(0.0f, 0.0f, -kay::sandbox::kLightShapeLength)) < 1e-5f);
}

TEST_CASE("sandbox::addDebugShapes draws the frustum of the shadow map with the lights")
{
    kay::sandbox::DebugShapesFrame frame;
    frame.shadowClipFromWorld = kay::math::perspectiveReverseZ(kay::math::radians(90.0f), 1.0f, 0.05f);
    const auto lines = [&](const DebugShapes& shapes)
    {
        DebugDraw draw;
        kay::sandbox::addDebugShapes(draw, shapes, frame);
        draw.beginFrame(0.0f);
        return std::vector<DebugLine>(draw.lines().begin(), draw.lines().end());
    };
    const std::vector<DebugLine> shadow = lines(DebugShapes{false, false, true});
    REQUIRE(shadow.size() == 12u);
    CHECK(shadow[0].color == kay::render::kDebugYellow);
    CHECK(lines(DebugShapes{true, true, false}).empty());
    frame.shadowClipFromWorld.reset(); // no light casts the shadow
    CHECK(lines(DebugShapes{false, false, true}).empty());
}

TEST_CASE("sandbox::addPartBoxes colors the boxes by the frustum of the culling")
{
    kay::rhi::DeviceDesc deviceDesc;
    deviceDesc.applicationName = "kay-tests";
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(deviceDesc);
    REQUIRE(device.has_value());
    std::optional<kay::render::GpuAssets> assets;
    assets.emplace(*device);
    const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);
    kay::assets::SceneAsset asset;
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.vertices = cube.vertices;
    mesh.indices.assign(cube.indices.begin(), cube.indices.end());
    kay::assets::MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size());
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
    asset.materials.emplace_back();
    const std::optional<u32> first = assets->addAsset(asset);
    REQUIRE(first.has_value());

    // A cube in front of a camera that looks along -Z, one behind it, and one with a mesh the GPU does not
    // have.
    kay::render::RenderView view;
    view.instances.push_back({*first, glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, -5.0f))});
    view.instances.push_back({*first, glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, 5.0f))});
    view.instances.push_back({*first + 1, Mat4(1.0f)});
    const Mat4 clipFromWorld = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);

    const auto colors = [&](const std::optional<Mat4>& culling)
    {
        DebugDraw draw;
        kay::sandbox::addPartBoxes(draw, view, *assets, culling);
        draw.beginFrame(0.0f);
        REQUIRE(draw.lines().size() == 24u);
        return std::vector<kay::render::DebugColor>{draw.lines()[0].color, draw.lines()[12].color};
    };
    CHECK(colors(clipFromWorld) ==
          std::vector<kay::render::DebugColor>{kay::render::kDebugGreen, kay::render::kDebugRed});
    // Without the culling every part is drawn.
    CHECK(colors(std::nullopt) ==
          std::vector<kay::render::DebugColor>{kay::render::kDebugGreen, kay::render::kDebugGreen});
    assets.reset();
}

TEST_CASE("sandbox::drawDebugShapesSection: its boxes turn each shape on and off, in a closed section")
{
    // ImGui without a renderer: its controls are pressed by their ID, as the mouse would.
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    constexpr const char* kWindow = "Panel";
    DebugShapes shapes;
    const auto frame = [&shapes]
    {
        ImGui::NewFrame();
        ImGui::Begin(kWindow);
        kay::sandbox::drawDebugShapesSection(shapes);
        ImGui::End();
        ImGui::EndFrame();
    };
    const auto press = [&frame](const char* control)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName(kWindow)->GetID(control));
        frame();
        frame();
    };
    frame();
    frame();

    // The section starts closed: its boxes are not there to press.
    press("Boxes of the parts");
    CHECK((shapes == DebugShapes{}));
    press("Debug");
    press("Boxes of the parts");
    CHECK((shapes == DebugShapes{true, false, false}));
    press("Frustum of the culling");
    CHECK((shapes == DebugShapes{true, true, false}));
    press("Lights");
    CHECK((shapes == DebugShapes{true, true, true}));
    press("Boxes of the parts");
    press("Frustum of the culling");
    CHECK((shapes == DebugShapes{false, false, true}));
    press("Lights");
    CHECK((shapes == DebugShapes{}));
    ImGui::DestroyContext();
}
