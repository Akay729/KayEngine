// SPDX-License-Identifier: MIT
#include "DebugShapes.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "kay/assets/Image.h"
#include "kay/core/Profile.h"
#include "kay/game/SceneView.h"
#include "kay/math/Bounds.h"

namespace kay::sandbox
{
namespace
{

// The small sphere where a point or spot light is, in meters.
constexpr f32 kLightMarkerRadius = 0.05f;

// The color of a light, brought to its brightest and encoded for the screen: a warm lamp stays warm.
[[nodiscard]] render::DebugColor lightColor(const math::Vec3& color)
{
    const f32 brightest = std::max({color.r, color.g, color.b});
    const math::Vec3 hue = brightest > 0.0f ? color / brightest : math::Vec3(1.0f);
    const auto byte = [](f32 linear)
    {
        return static_cast<u8>(std::clamp(assets::linearToSrgb(linear), 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return render::DebugColor{byte(hue.r), byte(hue.g), byte(hue.b)};
}

[[nodiscard]] render::DebugColor bodyColor(physics::BodyMotion motion, bool active)
{
    switch (motion)
    {
        case physics::BodyMotion::Static:
            return render::kDebugBlue;
        case physics::BodyMotion::Kinematic:
            return render::kDebugYellow;
        case physics::BodyMotion::Dynamic:
            return active ? render::kDebugGreen : render::kDebugCyan;
    }
    return render::kDebugWhite;
}

} // namespace

std::optional<DebugShapes> parseDebugShapes(std::string_view list)
{
    DebugShapes shapes;
    while (true)
    {
        const usize comma = list.find(',');
        const std::string_view name = list.substr(0, comma);
        if (name == "boxes")
        {
            shapes.boxes = true;
        }
        else if (name == "culling")
        {
            shapes.culling = true;
        }
        else if (name == "lights")
        {
            shapes.lights = true;
        }
        else if (name == "cells")
        {
            shapes.cells = true;
        }
        else if (name == "collision")
        {
            shapes.collision = true;
        }
        else if (name == "probes")
        {
            shapes.probes = true;
        }
        else if (name == "reflections")
        {
            shapes.reflections = true;
        }
        else if (name == "all")
        {
            shapes = DebugShapes{true, true, true, true, true, true, true};
        }
        else
        {
            return std::nullopt; // an empty name too
        }
        if (comma == std::string_view::npos)
        {
            return shapes;
        }
        list.remove_prefix(comma + 1);
    }
}

void addPartBoxes(render::DebugDraw& draw, const render::RenderView& view, const render::GpuAssets& assets,
                  const std::optional<math::Mat4>& cullingClipFromWorld)
{
    std::optional<math::Frustum> frustum;
    if (cullingClipFromWorld)
    {
        frustum = math::Frustum::fromViewProjection(*cullingClipFromWorld);
    }
    for (const render::RenderInstance& instance : view.instances)
    {
        if (instance.mesh >= assets.meshCount())
        {
            continue; // the Renderer skips it too
        }
        for (const render::GpuMeshPart& part : assets.mesh(instance.mesh).parts)
        {
            const math::Aabb bounds = math::transform(instance.world, part.bounds);
            const bool drawn = !instance.shadowOnly && (!frustum || frustum->intersects(bounds));
            draw.box(bounds, drawn ? render::kDebugGreen : render::kDebugRed); // nothing for an empty box
        }
    }
}

void addHighlight(render::DebugDraw& draw, const scene::World& world, scene::Entity entity)
{
    const auto* const mesh = world.get<scene::MeshInstance>(entity);
    const auto* const place = world.get<scene::WorldTransform>(entity);
    if (mesh != nullptr && place != nullptr)
    {
        draw.box(place->matrix(), mesh->bounds(), render::kDebugWhite); // nothing for an empty box
    }
}

void addLightShapes(render::DebugDraw& draw, const scene::Scene& scene)
{
    scene.world().each<const scene::LightSource, const scene::WorldTransform>(
        [&draw](const scene::LightSource& source, const scene::WorldTransform& place)
        {
            const render::RenderLight light = game::renderLight(source.light, place.matrix());
            const render::DebugColor color = lightColor(light.color);
            const f32 length = light.range > 0.0f ? light.range : kLightShapeLength;
            switch (light.type)
            {
                case assets::LightType::Directional:
                    draw.arrow(light.position, light.position + light.direction * kLightShapeLength, color);
                    break;
                case assets::LightType::Point:
                    draw.sphere({light.position, kLightMarkerRadius}, color);
                    if (light.range > 0.0f)
                    {
                        draw.sphere({light.position, light.range}, color);
                    }
                    break;
                case assets::LightType::Spot:
                    draw.sphere({light.position, kLightMarkerRadius}, color);
                    draw.cone(light.position, light.direction, light.outerConeAngle, length, color);
                    break;
            }
            draw.label(light.position, source.light.name, color);
        });
}

void addCellShapes(render::DebugDraw& draw, const scene::Scene& scene, const scene::VisibleCells* visible)
{
    const scene::CellGraph& graph = scene.cells();
    const u32 cameraCell = graph.cellAt(scene.camera().position);
    for (u32 i = 0; i < graph.cells().size(); ++i)
    {
        const assets::Cell& cell = graph.cells()[i];
        const bool seen = visible == nullptr || visible->isVisible(i);
        const render::DebugColor color = i == cameraCell ? render::kDebugWhite
                                         : seen          ? render::kDebugBlue
                                                         : render::kDebugRed;
        const math::Vec3 center = cell.bounds.center();
        const auto inside = [&center](const math::Vec3& corner)
        {
            return corner + glm::normalize(center - corner) * kCellInset;
        };
        for (const scene::CellGraph::Edge& edge : graph.edgesOf(i))
        {
            draw.line(inside(edge[0]), inside(edge[1]), color);
        }
        draw.label(center, cell.name, color);
    }
    for (const assets::Portal& portal : graph.portals())
    {
        // The outline, and a line from each corner to the one across: an opening, not a door.
        const usize count = portal.corners.size();
        for (usize i = 0; i < count; ++i)
        {
            draw.line(portal.corners[i], portal.corners[(i + 1) % count], render::kDebugYellow);
            if (i < count / 2)
            {
                draw.line(portal.corners[i], portal.corners[i + count / 2], render::kDebugYellow);
            }
        }
    }
}

void addPortalRects(render::DebugDraw& draw, const scene::VisibleCells& visible,
                    const math::Mat4& clipFromWorld, f32 nearPlane)
{
    const math::Mat4 worldFromClip = glm::inverse(clipFromWorld);
    const f32 depth = nearPlane / kPortalRectDistance; // of the reversed Z
    for (const scene::VisibleCells::SeenPortal& portal : visible.portals())
    {
        const math::Vec2& min = portal.rect.min;
        const math::Vec2& max = portal.rect.max;
        std::array<math::Vec3, 4> corners{math::Vec3(min.x, min.y, depth), math::Vec3(max.x, min.y, depth),
                                          math::Vec3(max.x, max.y, depth), math::Vec3(min.x, max.y, depth)};
        for (math::Vec3& corner : corners)
        {
            const math::Vec4 world = worldFromClip * math::Vec4(corner, 1.0f);
            corner = math::Vec3(world) / world.w;
        }
        for (usize i = 0; i < corners.size(); ++i)
        {
            draw.line(corners[i], corners[(i + 1) % corners.size()], render::kDebugCyan);
        }
    }
}

void addCollisionShapes(render::DebugDraw& draw, const physics::PhysicsWorld& physics, const math::Vec3& eye)
{
    const math::Vec3 reach(kCollisionShapesDistance);
    std::vector<physics::CollisionTriangle> triangles;
    // Not the body from whose eyes the camera looks: its lines would be all over the image.
    std::vector<physics::BodyId> around;
    physics.overlap(physics::CollisionShape::sphere(kEyeRadius), {eye}, around,
                    physics::CollisionLayer::Character);
    physics.collectTriangles({eye - reach, eye + reach}, kMaxCollisionTriangles, triangles,
                             around.empty()
                                 ? physics::kAllLayers
                                 : physics::kAllLayers.without(physics::CollisionLayer::Character));
    for (const physics::CollisionTriangle& triangle : triangles)
    {
        const render::DebugColor color = bodyColor(triangle.motion, triangle.active);
        std::array<math::Vec3, 3> corners = triangle.corners;
        for (math::Vec3& corner : corners)
        {
            corner = glm::mix(corner, eye, kCollisionShapesPull);
        }
        for (usize i = 0; i < corners.size(); ++i)
        {
            draw.line(corners[i], corners[(i + 1) % corners.size()], color);
        }
    }
}

void addDebugShapes(render::DebugDraw& draw, const DebugShapes& shapes, const DebugShapesFrame& frame)
{
    KAY_PROFILE_ZONE("Debug shapes");
    if (shapes.boxes && frame.view != nullptr && frame.assets != nullptr)
    {
        addPartBoxes(draw, *frame.view, *frame.assets, frame.cullingClipFromWorld);
    }
    // While the camera's own frustum is in use it is the edge of the image: there is nothing to see.
    if (shapes.culling && frame.frozen && frame.cullingClipFromWorld)
    {
        draw.frustum(*frame.cullingClipFromWorld, kCullingFrustumLength, render::kDebugCyan);
    }
    if (shapes.lights && frame.scene != nullptr)
    {
        addLightShapes(draw, *frame.scene);
    }
    if (shapes.lights && frame.shadowClipFromWorld)
    {
        draw.frustum(*frame.shadowClipFromWorld, kShadowFrustumLength, render::kDebugYellow);
    }
    if (shapes.cells && frame.scene != nullptr)
    {
        addCellShapes(draw, *frame.scene, frame.visibleCells);
        if (frame.visibleCells != nullptr)
        {
            addPortalRects(draw, *frame.visibleCells, frame.visibleClipFromWorld,
                           frame.scene->camera().nearPlane);
        }
    }
    if (shapes.collision && frame.physics != nullptr && frame.scene != nullptr)
    {
        addCollisionShapes(draw, *frame.physics, frame.scene->camera().position);
    }
}

void drawDebugShapesSection(DebugShapes& shapes)
{
    if (!ImGui::CollapsingHeader("Debug"))
    {
        return;
    }
    ImGui::Checkbox("Boxes of the parts", &shapes.boxes);
    ImGui::SetItemTooltip("Green: drawn. Red: left out by the culling.");
    ImGui::Checkbox("Frustum of the culling", &shapes.culling);
    ImGui::SetItemTooltip("Drawn while \"Freeze its view\" holds it: move the camera away to see it.");
    ImGui::Checkbox("Lights", &shapes.lights);
    ImGui::Checkbox("Cells and portals", &shapes.cells);
    ImGui::SetItemTooltip("Of a level that has them. White: the cell of the camera. Red: those it does not "
                          "see. Yellow: the portals. Cyan: where the image shows them.");
    ImGui::Checkbox("Collision shapes", &shapes.collision);
    ImGui::SetItemTooltip("Around the camera. Blue: they never move. Yellow: the game moves them. Green: the "
                          "physics does. Cyan: they sleep until something touches them.");
    ImGui::Checkbox("Light probes", &shapes.probes);
    ImGui::SetItemTooltip(
        "Of a level that kay-bake has lit, around the camera: a white sphere with the light of "
        "each. A red cross: inside something, not used.");
    ImGui::Checkbox("Reflection probes##shapes", &shapes.reflections);
    ImGui::SetItemTooltip("Of a level that kay-bake has lit: a mirror where each was drawn from, and the box "
                          "inside which the surfaces reflect it.");
}

} // namespace kay::sandbox
