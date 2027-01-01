// SPDX-License-Identifier: MIT
// The shapes that the sandbox draws with the debug drawing (sandbox/src/DebugShapes.h): the list of
// --debug-draw, the lights and the cells of a scene, and the boxes of the parts colored by the frustum of the
// culling.
#include <algorithm>
#include <cmath>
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
#include "kay/scene/VisibleCells.h"
#include "physics/PhysicsFixture.h"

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
    kay::scene::EntityDesc desc;
    desc.name = name;
    desc.transform = glm::translate(Mat4(1.0f), position);
    kay::assets::Light light;
    light.name = name;
    light.type = type;
    light.range = range;
    scene.world().add(scene.createEntity(desc), kay::scene::LightSource(light));
}

} // namespace

TEST_CASE("sandbox::parseDebugShapes reads the list of --debug-draw")
{
    CHECK(kay::sandbox::parseDebugShapes("boxes") == DebugShapes{true, false, false});
    CHECK(kay::sandbox::parseDebugShapes("lights,culling") == DebugShapes{false, true, true});
    CHECK(kay::sandbox::parseDebugShapes("boxes,lights,boxes") == DebugShapes{true, false, true});
    CHECK(kay::sandbox::parseDebugShapes("cells") == DebugShapes{false, false, false, true});
    CHECK(kay::sandbox::parseDebugShapes("collision") == DebugShapes{false, false, false, false, true});
    CHECK(kay::sandbox::parseDebugShapes("probes") == DebugShapes{false, false, false, false, false, true});
    CHECK(kay::sandbox::parseDebugShapes("reflections") ==
          DebugShapes{false, false, false, false, false, false, true});
    CHECK(kay::sandbox::parseDebugShapes("all") == DebugShapes{true, true, true, true, true, true, true});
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

TEST_CASE("sandbox::addCellShapes draws the cells, the one of the camera in white, and the portals")
{
    kay::assets::SceneAsset level;
    for (const f32 x : {0.0f, 4.0f})
    {
        kay::assets::Cell& cell = level.cells.emplace_back();
        cell.name = x == 0.0f ? "a" : "b";
        cell.bounds = {Vec3(x, 0.0f, 0.0f), Vec3(x + 4.0f, 3.0f, 3.0f)};
        cell.planes = {{Vec3(1.0f, 0.0f, 0.0f), -x},   {Vec3(-1.0f, 0.0f, 0.0f), x + 4.0f},
                       {Vec3(0.0f, 1.0f, 0.0f), 0.0f}, {Vec3(0.0f, -1.0f, 0.0f), 3.0f},
                       {Vec3(0.0f, 0.0f, 1.0f), 0.0f}, {Vec3(0.0f, 0.0f, -1.0f), 3.0f}};
    }
    kay::assets::Portal& portal = level.portals.emplace_back();
    portal.cells = {0, 1};
    portal.corners = {{4.0f, 0.0f, 1.0f}, {4.0f, 0.0f, 2.0f}, {4.0f, 2.0f, 2.0f}, {4.0f, 2.0f, 1.0f}};
    kay::scene::Scene scene;
    static_cast<void>(scene.addAsset(level));
    scene.camera().position = Vec3(6.0f, 1.0f, 1.0f); // in b
    kay::sandbox::DebugShapesFrame frame;
    frame.scene = &scene;
    DebugDraw draw;
    kay::sandbox::addDebugShapes(draw, DebugShapes{false, false, false, true}, frame);
    draw.beginFrame(0.0f);
    // Twelve edges for each cell; the four sides of the portal and its two diagonals.
    REQUIRE(draw.lines().size() == 12u + 12u + 6u);
    CHECK(draw.lines()[0].color == kay::render::kDebugBlue);
    CHECK(draw.lines()[12].color == kay::render::kDebugWhite);
    CHECK(draw.lines()[24].color == kay::render::kDebugYellow);
    // The edges are inside the cell, close to its walls.
    for (const DebugLine& line : draw.lines().subspan(12, 12))
    {
        CHECK(scene.cells().cellAt(line.from) == 1u);
        CHECK(line.from.x > 4.01f);
        CHECK(std::min(line.from.x - 4.0f, 8.0f - line.from.x) < kay::sandbox::kCellInset);
    }
    REQUIRE(draw.labels().size() == 2u);
    CHECK(draw.labels()[0].text == "a");
    CHECK(draw.labels()[1].text == "b");
    CHECK(draw.labels()[1].position == Vec3(6.0f, 1.5f, 1.5f));

    // With the cells that the camera sees: looking away from the door, a is not among them.
    kay::scene::VisibleCells visible;
    kay::scene::Camera& camera = scene.camera();
    const auto update = [&](const Vec3& target)
    {
        camera.lookAt(target);
        frame.visibleClipFromWorld = camera.projectionMatrix(1.0f) * camera.viewMatrix();
        visible.update(scene.cells(), camera.position, frame.visibleClipFromWorld);
        frame.visibleCells = &visible;
        kay::sandbox::addDebugShapes(draw, DebugShapes{false, false, false, true}, frame);
        draw.beginFrame(0.0f);
    };
    update(Vec3(8.0f, 1.0f, 1.0f));
    REQUIRE(draw.lines().size() == 30u);
    CHECK(draw.lines()[0].color == kay::render::kDebugRed);
    CHECK(draw.lines()[12].color == kay::render::kDebugWhite);
    // Toward the door it is, and the door has its rectangle: just before the eye, around the portal.
    update(Vec3(4.0f, 1.0f, 1.5f));
    REQUIRE(draw.lines().size() == 30u + 4u);
    CHECK(draw.lines()[0].color == kay::render::kDebugBlue);
    REQUIRE(visible.portals().size() == 1);
    for (const DebugLine& line : draw.lines().subspan(30))
    {
        CHECK(line.color == kay::render::kDebugCyan);
        const Vec3 forward = glm::normalize(Vec3(4.0f, 1.0f, 1.5f) - camera.position);
        CHECK(glm::dot(line.from - camera.position, forward) ==
              doctest::Approx(kay::sandbox::kPortalRectDistance).epsilon(0.001));
        const kay::math::Vec4 clip = frame.visibleClipFromWorld * kay::math::Vec4(line.from, 1.0f);
        CHECK(std::abs(clip.x / clip.w) < 1.0f);
        CHECK(std::abs(clip.x / clip.w) > 0.1f);
    }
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

TEST_CASE("sandbox::addDebugShapes draws the collision shapes around the camera, colored by what moves them")
{
    kay::tests::PhysicsFixture physics;
    kay::scene::Scene scene;
    const Vec3 eye(0.0f, 2.0f, 0.0f);
    scene.camera().position = eye;
    kay::sandbox::DebugShapesFrame frame;
    frame.scene = &scene;
    frame.physics = &physics.world;
    DebugDraw draw;
    const auto shapes = [&]
    {
        kay::sandbox::addDebugShapes(draw, DebugShapes{false, false, false, false, true}, frame);
        draw.beginFrame(0.0f);
        return draw.lines();
    };
    CHECK(shapes().empty());

    // One too far away, and a cube that falls. Two triangles for each side of a cube.
    static_cast<void>(physics.addCube({0.0f, 2.0f, -3.0f * kay::sandbox::kCollisionShapesDistance}));
    const kay::physics::BodyId cube = physics.addCube({0.0f, 2.0f, -4.0f});
    REQUIRE(shapes().size() == 36u);
    for (const DebugLine& line : draw.lines())
    {
        CHECK(line.color == kay::render::kDebugGreen);
        // On the line between the eye and a corner of the cube, a little nearer.
        const Vec3 corner = eye + (line.from - eye) / (1.0f - kay::sandbox::kCollisionShapesPull);
        const Vec3 local = glm::abs(corner - Vec3(0.0f, 2.0f, -4.0f));
        CHECK(glm::distance(local, Vec3(0.5f)) < 1e-4f);
    }
    // Asleep on the floor.
    static_cast<void>(physics.addFloor());
    physics.step(180);
    CHECK_FALSE(physics.world.isActive(cube));
    std::vector<kay::render::DebugColor> colors;
    for (const DebugLine& line : shapes())
    {
        if (std::ranges::find(colors, line.color) == colors.end())
        {
            colors.push_back(line.color);
        }
    }
    CHECK(colors.size() == 2u);
    CHECK(std::ranges::find(colors, kay::render::kDebugBlue) != colors.end());
    CHECK(std::ranges::find(colors, kay::render::kDebugCyan) != colors.end());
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
    press("Cells and portals");
    CHECK((shapes == DebugShapes{false, false, false, true}));
    press("Cells and portals");
    press("Collision shapes");
    CHECK((shapes == DebugShapes{false, false, false, false, true}));
    press("Collision shapes");
    press("Light probes");
    CHECK((shapes == DebugShapes{false, false, false, false, false, true}));
    press("Light probes");
    press("Reflection probes##shapes");
    CHECK((shapes == DebugShapes{false, false, false, false, false, false, true}));
    press("Reflection probes##shapes");
    CHECK((shapes == DebugShapes{}));
    ImGui::DestroyContext();
}
