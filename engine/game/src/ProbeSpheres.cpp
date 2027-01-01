// SPDX-License-Identifier: MIT
#include "kay/game/ProbeSpheres.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "kay/assets/Mesh.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"

namespace kay::game
{
namespace
{

constexpr u32 kSphereSlices = 16;
constexpr u32 kSphereStacks = 8;

// The probes of `grid` along `axis` that are within `reach` of `center`, as the first and one past the last.
[[nodiscard]] std::pair<u32, u32> probesWithin(const assets::LightProbeGrid& grid, int axis, f32 center,
                                               f32 reach)
{
    const auto count = static_cast<f32>(grid.counts[static_cast<usize>(axis)]);
    const f32 step = grid.step()[axis];
    const f32 first = (center - reach - grid.min[axis]) / step - 0.5f;
    const f32 last = (center + reach - grid.min[axis]) / step - 0.5f;
    return {static_cast<u32>(std::clamp(std::ceil(first), 0.0f, count)),
            static_cast<u32>(std::clamp(std::floor(last) + 1.0f, 0.0f, count))};
}

void addCross(render::DebugDraw& draw, const math::Vec3& center, f32 radius)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        math::Vec3 arm(0.0f);
        arm[axis] = radius;
        draw.line(center - arm, center + arm, render::kDebugRed);
    }
}

} // namespace

assets::SceneAsset makeProbeSphere()
{
    assets::SceneAsset asset;
    assets::Material material;
    material.name = "Light probe";
    material.metallicFactor = 0.0f;
    material.roughnessFactor = 1.0f;
    asset.materials.push_back(std::move(material));

    assets::Mesh sphere = assets::makeSphere(1.0f, kSphereSlices, kSphereStacks);
    assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "Light probe";
    mesh.vertices = std::move(sphere.vertices);
    mesh.indices.assign(sphere.indices.begin(), sphere.indices.end());
    assets::MeshPart& part = mesh.parts.emplace_back();
    part.indexCount = static_cast<u32>(mesh.indices.size());
    part.material = 0;
    part.bounds = sphere.bounds;
    mesh.bounds = sphere.bounds;
    return asset;
}

u32 addProbeSpheres(render::RenderView& view, render::DebugDraw& draw, const assets::LightProbes& probes,
                    u32 sphere)
{
    KAY_PROFILE_ZONE("Spheres of the probes");
    const math::Vec3 eye = view.camera.position;
    u32 added = 0;
    for (const assets::LightProbeGrid& grid : probes.grids)
    {
        const math::Vec3 step = grid.step();
        const f32 spacing = std::min({step.x, step.y, step.z});
        const f32 radius = spacing * kProbeSphereRadius;
        const f32 reach = spacing * kProbeSpheresReach;
        const auto [firstX, endX] = probesWithin(grid, 0, eye.x, reach);
        const auto [firstY, endY] = probesWithin(grid, 1, eye.y, reach);
        const auto [firstZ, endZ] = probesWithin(grid, 2, eye.z, reach);
        for (u32 z = firstZ; z < endZ; ++z)
        {
            for (u32 y = firstY; y < endY; ++y)
            {
                for (u32 x = firstX; x < endX; ++x)
                {
                    const math::Vec3 position = grid.positionOf(x, y, z);
                    if (glm::distance(position, eye) > reach)
                    {
                        continue;
                    }
                    const assets::LightProbe& probe =
                        probes.probes[grid.first + x + grid.counts[0] * (y + grid.counts[1] * z)];
                    if (probe.isInside != 0)
                    {
                        addCross(draw, position, radius);
                        continue;
                    }
                    view.ambientLights.push_back(probe.illuminance());
                    render::RenderInstance instance(
                        sphere, glm::scale(glm::translate(math::Mat4(1.0f), position), math::Vec3(radius)));
                    instance.ambientLight = static_cast<u32>(view.ambientLights.size());
                    instance.castsShadow = false;
                    view.instances.push_back(instance);
                    ++added;
                }
            }
        }
    }
    return added;
}

} // namespace kay::game
