// SPDX-License-Identifier: MIT
#include "SceneView.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <utility>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{
namespace
{

// True when one cell is in both lists.
[[nodiscard]] bool shareCell(std::span<const u32> a, std::span<const u32> b)
{
    return std::ranges::any_of(a, [b](u32 cell) { return std::ranges::find(b, cell) != b.end(); });
}

} // namespace

math::Vec3 fallbackLightDirection()
{
    return glm::normalize(math::Vec3(-0.3f, -1.0f, -0.5f));
}

bool addFallbackLight(scene::Scene& scene)
{
    if (scene.world().store<scene::LightSource>().size() > 0)
    {
        return false;
    }
    // A light shines along its entity's -Z axis: the inverse of a view matrix turns a camera's -Z, the
    // direction it looks along, into the world direction it was built with.
    scene::EntityDesc desc;
    desc.name = "Fallback light";
    desc.transform =
        glm::inverse(glm::lookAt(math::Vec3(0.0f), fallbackLightDirection(), math::Vec3(0.0f, 1.0f, 0.0f)));
    assets::Light light;
    light.name = desc.name;
    light.type = assets::LightType::Directional;
    light.intensity = kFallbackLightIlluminance;
    scene.world().add(scene.createEntity(desc), scene::LightSource(std::move(light)));
    return true;
}

void addLightCircle(scene::Scene& scene, const math::Vec3& center, u32 count)
{
    for (u32 i = 0; i < count; ++i)
    {
        const f32 angle = 2.0f * math::kPi * static_cast<f32>(i) / static_cast<f32>(count);
        scene::EntityDesc desc;
        desc.name = "Circle light";
        desc.transform =
            glm::translate(math::Mat4(1.0f),
                           center + kLightCircleRadius * math::Vec3(std::cos(angle), 0.0f, std::sin(angle)));
        assets::Light light;
        light.name = desc.name;
        light.type = assets::LightType::Point;
        light.intensity = kLightCircleIntensity / static_cast<f32>(count);
        scene.world().add(scene.createEntity(desc), scene::LightSource(std::move(light)));
    }
}

HiddenFromView fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view,
                              const scene::VisibleCells* visible)
{
    KAY_PROFILE_ZONE("Fill render view");
    view.clear();
    const scene::Camera& camera = scene.camera();
    view.camera.view = camera.viewMatrix();
    view.camera.projection = camera.projectionMatrix(aspect);
    view.camera.position = camera.position;
    view.camera.nearPlane = camera.nearPlane;
    view.camera.ev100 = camera.ev100();

    HiddenFromView hidden;
    // The cells of the light that casts the shadow, none when it reaches everywhere. Only the first spot that
    // asks for it does (render::Renderer).
    std::optional<std::span<const u32>> shadowCells;
    scene.world().each<const scene::LightSource, const scene::WorldTransform>(
        [&](const scene::LightSource& source, const scene::WorldTransform& place)
        {
            const assets::Light& light = source.light;
            const std::span<const u32> cells = source.cells();
            if (visible != nullptr && !visible->isVisible(cells))
            {
                ++hidden.lights;
                return;
            }
            view.lights.push_back(renderLight(light, place.matrix()));
            if (light.castsShadow && light.type == assets::LightType::Spot && !shadowCells)
            {
                shadowCells = cells;
            }
        });

    // With where each instance was in the frame before, for the velocity.
    scene.world().each<const scene::MeshInstance, const scene::WorldTransform>(
        [&](const scene::MeshInstance& source, const scene::WorldTransform& place)
        {
            bool shadowOnly = false;
            if (visible != nullptr)
            {
                const std::span<const u32> cells = source.cells();
                if (!visible->isVisible(cells))
                {
                    if (!shadowCells || !(shadowCells->empty() || shareCell(cells, *shadowCells)))
                    {
                        ++hidden.instances;
                        return;
                    }
                    shadowOnly = true;
                    ++hidden.shadowOnly;
                }
            }
            render::RenderInstance& instance =
                view.instances.emplace_back(source.mesh(), place.matrix(), place.previous());
            instance.shadowOnly = shadowOnly;
        });
    return hidden;
}

render::RenderLight renderLight(const assets::Light& light, const math::Mat4& world)
{
    render::RenderLight out;
    out.type = light.type;
    // The light sits at the entity's origin and shines along its -Z axis, which a scale may have lengthened.
    out.position = math::Vec3(world[3]);
    const math::Vec3 axis(world[2]);
    const f32 length = glm::length(axis);
    out.direction = length > 0.0f ? -axis / length : math::Vec3(0.0f, 0.0f, -1.0f);
    out.color = math::Vec3(light.color[0], light.color[1], light.color[2]);
    out.intensity = light.intensity;
    out.range = light.range;
    out.innerConeAngle = light.innerConeAngle;
    out.outerConeAngle = light.outerConeAngle;
    out.castsShadow = light.castsShadow;
    return out;
}

} // namespace kay::sandbox
