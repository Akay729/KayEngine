// SPDX-License-Identifier: MIT
#include "SceneView.h"

#include <cmath>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{

math::Vec3 fallbackLightDirection()
{
    return glm::normalize(math::Vec3(-0.3f, -1.0f, -0.5f));
}

bool addFallbackLight(scene::Scene& scene)
{
    if (scene.lightCount() > 0)
    {
        return false;
    }
    // A light shines along its node's -Z axis: the inverse of a view matrix turns a camera's -Z, the
    // direction it looks along, into the world direction it was built with.
    scene::NodeDesc desc;
    desc.name = "Fallback light";
    desc.localTransform =
        glm::inverse(glm::lookAt(math::Vec3(0.0f), fallbackLightDirection(), math::Vec3(0.0f, 1.0f, 0.0f)));
    const scene::NodeHandle node = scene.createNode(desc);
    assets::Light light;
    light.name = desc.name;
    light.type = assets::LightType::Directional;
    light.intensity = kFallbackLightIlluminance;
    static_cast<void>(scene.createLight(node, light));
    return true;
}

void addLightCircle(scene::Scene& scene, const math::Vec3& center, u32 count)
{
    for (u32 i = 0; i < count; ++i)
    {
        const f32 angle = 2.0f * math::kPi * static_cast<f32>(i) / static_cast<f32>(count);
        scene::NodeDesc desc;
        desc.name = "Circle light";
        desc.localTransform =
            glm::translate(math::Mat4(1.0f),
                           center + kLightCircleRadius * math::Vec3(std::cos(angle), 0.0f, std::sin(angle)));
        const scene::NodeHandle node = scene.createNode(desc);
        assets::Light light;
        light.name = desc.name;
        light.type = assets::LightType::Point;
        light.intensity = kLightCircleIntensity / static_cast<f32>(count);
        static_cast<void>(scene.createLight(node, light));
    }
}

void fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view)
{
    KAY_PROFILE_ZONE("Fill render view");
    view.clear();
    const scene::Camera& camera = scene.camera();
    view.camera.view = camera.viewMatrix();
    view.camera.projection = camera.projectionMatrix(aspect);
    view.camera.position = camera.position;
    view.camera.nearPlane = camera.nearPlane;
    view.camera.ev100 = camera.ev100();

    // With where each instance was in the frame before, for the velocity.
    scene.forEachMeshInstance(
        [&scene, &view](scene::MeshInstanceHandle handle, u32 mesh, const math::Mat4& world)
        {
            view.instances.push_back(
                render::RenderInstance{mesh, world, scene.previousWorldTransform(scene.node(handle))});
        });

    scene.forEachLight([&view](scene::LightHandle, const assets::Light& light, const math::Mat4& world)
                       { view.lights.push_back(renderLight(light, world)); });
}

render::RenderLight renderLight(const assets::Light& light, const math::Mat4& world)
{
    render::RenderLight out;
    out.type = light.type;
    // The light sits at the node's origin and shines along its -Z axis, which a scale may have lengthened.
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
