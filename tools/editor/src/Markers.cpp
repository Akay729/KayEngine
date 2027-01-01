// SPDX-License-Identifier: MIT
#include "Markers.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "LevelScene.h"
#include "Selection.h"
#include "kay/game/SceneView.h"
#include "kay/render/RenderView.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace kay::editor
{
namespace
{

constexpr f32 kRadius = 0.08f;        // of a marker, in meters
constexpr f32 kPickPixels = 9.0f;     // the radius of what can be clicked, at least
constexpr f32 kArrowLength = 0.5f;    // meters
constexpr f32 kPersonHeight = 1.8f;   // meters
constexpr f32 kUnlimitedRange = 2.0f; // what is drawn of the reach of a light that has no limit, in meters

// The color of a light, as bright as it can be: a dim lamp shows its color too.
[[nodiscard]] render::DebugColor markerColor(const math::Vec3& color)
{
    const f32 most = std::max({color.r, color.g, color.b});
    if (!(most > 0.0f))
    {
        return render::kDebugWhite;
    }
    const auto channel = [most](f32 value)
    {
        return static_cast<u8>(std::lround(255.0f * std::pow(std::max(value, 0.0f) / most, 1.0f / 2.2f)));
    };
    return {channel(color.r), channel(color.g), channel(color.b)};
}

void addLight(render::DebugDraw& draw, const assets::Light& source, const math::Mat4& world)
{
    const render::RenderLight light = game::renderLight(source, world);
    const render::DebugColor color = markerColor(light.color);
    draw.sphere({light.position, kRadius}, color);
    if (light.type != assets::LightType::Point)
    {
        draw.arrow(light.position, light.position + light.direction * kArrowLength, color);
    }
}

// What the light reaches, and a larger sphere around its marker.
void addReach(render::DebugDraw& draw, const assets::Light& source, const math::Mat4& world,
              render::DebugColor color)
{
    const render::RenderLight light = game::renderLight(source, world);
    draw.sphere({light.position, 1.5f * kRadius}, color);
    if (light.type == assets::LightType::Spot)
    {
        draw.cone(light.position, light.direction, light.outerConeAngle,
                  light.range > 0.0f ? light.range : kUnlimitedRange, color);
    }
    else if (light.type == assets::LightType::Point && light.range > 0.0f)
    {
        draw.sphere({light.position, light.range}, color);
    }
}

// Where somebody starts to play: as tall as a person, with an arrow where they look.
void addStart(render::DebugDraw& draw, const math::Mat4& world, render::DebugColor color)
{
    const math::Vec3 feet(world[3]);
    const math::Vec3 half(0.3f, 0.0f, 0.3f);
    draw.box(math::Aabb{feet - half, feet + half + math::Vec3(0.0f, kPersonHeight, 0.0f)}, color);
    const math::Vec3 eyes = feet + math::Vec3(0.0f, 0.9f * kPersonHeight, 0.0f);
    draw.arrow(eyes, eyes - glm::normalize(math::Vec3(world[2])) * kArrowLength, color);
}

void addAxes(render::DebugDraw& draw, const math::Mat4& world, f32 length)
{
    const math::Vec3 center(world[3]);
    const auto axis = [&](int column, render::DebugColor color)
    {
        const math::Vec3 direction(world[column]);
        const f32 size = glm::length(direction);
        if (size > 0.0f)
        {
            draw.line(center, center + direction * (length / size), color);
        }
    };
    axis(0, render::kDebugRed);
    axis(1, render::kDebugGreen);
    axis(2, render::kDebugBlue);
}

} // namespace

Ray rayThrough(const scene::Camera& camera, const math::Vec2& pixel, platform::Extent2D size)
{
    const auto width = static_cast<f32>(size.width);
    const auto height = static_cast<f32>(size.height);
    const f32 halfHeight = std::tan(camera.verticalFov * 0.5f); // of the image, a meter away
    const f32 x = (2.0f * pixel.x / width - 1.0f) * halfHeight * width / height;
    const f32 y = (1.0f - 2.0f * pixel.y / height) * halfHeight;
    const math::Mat4 world = glm::inverse(camera.viewMatrix());
    return {camera.position, glm::normalize(math::Vec3(world * math::Vec4(x, y, -1.0f, 0.0f)))};
}

void addMarkers(render::DebugDraw& draw, const scene::Level& level, const LevelScene& scene)
{
    const scene::World& world = scene.scene().world();
    for (const scene::LevelNode& node : level.nodes)
    {
        const auto* const place = world.get<scene::WorldTransform>(scene.entity(node.id));
        if (place == nullptr)
        {
            continue;
        }
        if (node.light)
        {
            addLight(draw, *node.light, place->matrix());
        }
        if (node.start)
        {
            addStart(draw, place->matrix(), render::kDebugGreen);
        }
        else if (!node.light && !node.mesh.isValid())
        {
            addAxes(draw, place->matrix(), kRadius);
        }
    }
}

void addSelection(render::DebugDraw& draw, const scene::Level& level, const LevelScene& scene,
                  const Selection& selection)
{
    const scene::World& world = scene.scene().world();
    for (const u32 id : selection.nodes())
    {
        const std::optional<usize> index = scene::findNode(level, id);
        const scene::Entity entity = scene.entity(id);
        const auto* const place = world.get<scene::WorldTransform>(entity);
        if (!index || place == nullptr)
        {
            continue;
        }
        const scene::LevelNode& node = level.nodes[*index];
        const render::DebugColor color =
            id == selection.active() ? render::kDebugYellow : render::kDebugWhite;
        if (const auto* const mesh = world.get<scene::MeshInstance>(entity))
        {
            draw.box(place->matrix(), mesh->bounds(), color);
        }
        if (node.light)
        {
            addReach(draw, *node.light, place->matrix(), color);
        }
        if (node.reflection)
        {
            // Its box, and the point that the picture is drawn from.
            const math::Vec3 halfSize = node.reflection->size * 0.5f;
            draw.box(place->matrix(), {-halfSize, halfSize}, color);
            draw.sphere({math::Vec3(place->matrix() * math::Vec4(node.reflection->offset, 1.0f)), kRadius},
                        color);
        }
        if (node.start)
        {
            addStart(draw, place->matrix(), color);
        }
        else if (!node.light && !node.mesh.isValid())
        {
            addAxes(draw, place->matrix(), 2.0f * kRadius);
        }
    }
}

std::optional<u32> findMarker(const scene::Level& level, const LevelScene& scene, const Ray& ray,
                              f32 pixelAngle, f32 limit)
{
    std::optional<u32> found;
    const scene::World& world = scene.scene().world();
    for (const scene::LevelNode& node : level.nodes)
    {
        if (node.mesh.isValid())
        {
            continue;
        }
        const auto* const place = world.get<scene::WorldTransform>(scene.entity(node.id));
        if (place == nullptr)
        {
            continue;
        }
        // The marker of a start is a person: the nearest point of their axis to the ray would do, and the
        // middle of them is enough.
        const math::Vec3 center =
            math::Vec3(place->matrix()[3]) + math::Vec3(0.0f, node.start ? 0.5f * kPersonHeight : 0.0f, 0.0f);
        const f32 along = glm::dot(center - ray.origin, ray.direction);
        const f32 radius =
            std::max(node.start ? 0.5f * kPersonHeight : kRadius, kPickPixels * pixelAngle * along);
        const f32 aside = glm::length(center - (ray.origin + ray.direction * along));
        // One that is inside a mesh, such as the light in a bulb, counts as in front of it.
        if (along > 0.0f && aside <= radius && along - radius < limit)
        {
            limit = along - radius;
            found = node.id;
        }
    }
    return found;
}

math::Aabb selectionBounds(const scene::Level& level, const LevelScene& scene, const Selection& selection)
{
    math::Aabb bounds;
    const scene::World& world = scene.scene().world();
    std::unordered_set<u32> carried;                 // the chosen ones and all that is below them
    for (const scene::LevelNode& node : level.nodes) // the parents come first
    {
        if (!selection.contains(node.id) && !carried.contains(node.parent))
        {
            continue;
        }
        carried.insert(node.id);
        const scene::Entity entity = scene.entity(node.id);
        const auto* const place = world.get<scene::WorldTransform>(entity);
        if (place == nullptr)
        {
            continue;
        }
        if (const auto* const mesh = world.get<scene::MeshInstance>(entity))
        {
            bounds.merge(math::transform(place->matrix(), mesh->bounds()));
        }
        else
        {
            const math::Vec3 center(place->matrix()[3]);
            bounds.merge({center - kRadius, center + kRadius});
        }
    }
    return bounds;
}

} // namespace kay::editor
