// SPDX-License-Identifier: MIT
#include "SceneView.h"

#include "kay/assets/SceneAsset.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{

void fillRenderView(const scene::Scene& scene, f32 aspect, render::RenderView& view)
{
    view.clear();
    const scene::Camera& camera = scene.camera();
    view.camera.view = camera.viewMatrix();
    view.camera.projection = camera.projectionMatrix(aspect);
    view.camera.position = camera.position;
    view.camera.nearPlane = camera.nearPlane;

    scene.forEachMeshInstance([&view](scene::MeshInstanceHandle, u32 mesh, const math::Mat4& world)
                              { view.instances.push_back(render::RenderInstance{mesh, world}); });

    scene.forEachLight(
        [&view](scene::LightHandle, const assets::Light& light, const math::Mat4& world)
        {
            render::RenderLight out;
            out.type = light.type;
            // The light sits at the node's origin and shines along its -Z axis, which a scale may have
            // lengthened.
            out.position = math::Vec3(world[3]);
            const math::Vec3 axis(world[2]);
            const f32 length = glm::length(axis);
            out.direction = length > 0.0f ? -axis / length : math::Vec3(0.0f, 0.0f, -1.0f);
            out.color = math::Vec3(light.color[0], light.color[1], light.color[2]);
            out.intensity = light.intensity;
            out.range = light.range;
            out.innerConeAngle = light.innerConeAngle;
            out.outerConeAngle = light.outerConeAngle;
            view.lights.push_back(out);
        });
}

} // namespace kay::sandbox
