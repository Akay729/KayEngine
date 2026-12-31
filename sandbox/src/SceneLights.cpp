// SPDX-License-Identifier: MIT
#include "SceneLights.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

namespace kay::sandbox
{
namespace
{

// Turns `placement` towards `direction`, of length 1. Straight up or down, where every yaw is the same, the
// yaw stays as it was, and the result is false.
bool turnTowards(LightPlacement& placement, const math::Vec3& direction)
{
    const f32 horizontal = std::hypot(direction.x, direction.z);
    placement.pitch = std::atan2(direction.y, horizontal);
    if (horizontal <= 1e-4f)
    {
        return false;
    }
    placement.yaw = std::atan2(-direction.x, -direction.z);
    return true;
}

// A light on a node with the world transform `world`: at its origin, shining along its -Z axis.
[[nodiscard]] import::PlacedLight placedLight(const assets::Light& light, const math::Mat4& world)
{
    const math::Vec3 position(world[3]);
    const math::Vec3 axis(world[2]);
    import::PlacedLight placed;
    placed.light = light;
    placed.position = {position.x, position.y, position.z};
    if (glm::length(axis) > 0.0f)
    {
        const math::Vec3 direction = -glm::normalize(axis);
        placed.direction = {direction.x, direction.y, direction.z};
    }
    return placed;
}

} // namespace

math::Mat4 lightTransform(const LightPlacement& placement)
{
    const math::Mat4 position = glm::translate(math::Mat4(1.0f), placement.position);
    const math::Mat4 turned = glm::rotate(position, placement.yaw, math::Vec3(0.0f, 1.0f, 0.0f));
    return glm::rotate(turned, placement.pitch, math::Vec3(1.0f, 0.0f, 0.0f));
}

LightPlacement lightPlacement(const math::Mat4& world)
{
    LightPlacement placement;
    placement.position = math::Vec3(world[3]);
    const math::Vec3 axis(world[2]);
    if (glm::length(axis) > 0.0f && !turnTowards(placement, -glm::normalize(axis)))
    {
        // The yaw of a vertical light is in the node's X axis, which no pitch moves.
        placement.yaw = std::atan2(-world[0].z, world[0].x);
    }
    return placement;
}

std::vector<import::PlacedLight> placedLights(const assets::SceneAsset& asset)
{
    std::vector<import::PlacedLight> lights;
    for (const assets::Node& node : asset.nodes)
    {
        if (node.light != assets::kNoIndex)
        {
            lights.push_back(
                placedLight(asset.lights[node.light], math::matrixFromColumns(node.worldTransform)));
        }
    }
    return lights;
}

std::vector<import::PlacedLight> placedLights(const scene::Scene& scene)
{
    std::vector<import::PlacedLight> lights;
    lights.reserve(scene.lightCount());
    scene.forEachLight([&lights](scene::LightHandle, const assets::Light& light, const math::Mat4& world)
                       { lights.push_back(placedLight(light, world)); });
    return lights;
}

void chooseShadowLight(scene::Scene& scene, scene::LightHandle light)
{
    std::vector<scene::LightHandle> lights;
    scene.forEachLight([&lights](scene::LightHandle handle, const assets::Light&, const math::Mat4&)
                       { lights.push_back(handle); });
    for (const scene::LightHandle handle : lights)
    {
        scene.light(handle).castsShadow = handle == light;
    }
}

bool chooseShadowLight(scene::Scene& scene, std::string_view name)
{
    std::optional<scene::LightHandle> chosen;
    scene.forEachLight(
        [&chosen, name](scene::LightHandle handle, const assets::Light& light, const math::Mat4&)
        {
            if (!chosen && light.type == assets::LightType::Spot && light.name == name)
            {
                chosen = handle;
            }
        });
    if (!chosen)
    {
        return false;
    }
    chooseShadowLight(scene, *chosen);
    return true;
}

scene::LightHandle addLight(scene::Scene& scene, const import::PlacedLight& light)
{
    LightPlacement placement;
    placement.position = math::Vec3(light.position[0], light.position[1], light.position[2]);
    const math::Vec3 direction(light.direction[0], light.direction[1], light.direction[2]);
    if (glm::length(direction) > 0.0f)
    {
        turnTowards(placement, glm::normalize(direction));
    }
    scene::NodeDesc desc;
    desc.name = light.light.name;
    desc.localTransform = lightTransform(placement);
    return scene.createLight(scene.createNode(desc), light.light);
}

std::filesystem::path lightsPath(const std::filesystem::path& scenePath)
{
    std::filesystem::path path = scenePath;
    path.replace_extension(import::kLightsFileSuffix);
    return path;
}

std::vector<std::filesystem::path> lightsSavePaths(const std::filesystem::path& scenePath,
                                                   const std::filesystem::path& scenesFolder,
                                                   const std::filesystem::path& sourceFolder)
{
    std::vector<std::filesystem::path> paths;
    std::error_code error;
    const bool copied = std::filesystem::equivalent(scenePath.parent_path(), scenesFolder, error) &&
                        std::filesystem::is_regular_file(sourceFolder / scenePath.filename(), error);
    if (copied)
    {
        paths.push_back(lightsPath(sourceFolder / scenePath.filename()));
    }
    paths.push_back(lightsPath(scenePath));
    return paths;
}

bool saveSceneLights(const scene::Scene& scene, std::span<const std::filesystem::path> paths)
{
    const std::vector<import::PlacedLight> lights = placedLights(scene);
    return std::all_of(paths.begin(), paths.end(), [&lights](const std::filesystem::path& path)
                       { return import::saveLights(lights, path); });
}

} // namespace kay::sandbox
