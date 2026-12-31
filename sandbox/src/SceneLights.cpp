// SPDX-License-Identifier: MIT
#include "SceneLights.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <system_error>
#include <utility>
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

// A light on an entity with the world transform `world`: at its origin, shining along its -Z axis.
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
        // The yaw of a vertical light is in the entity's X axis, which no pitch moves.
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
    lights.reserve(scene.world().store<scene::LightSource>().size());
    scene.world().each<const scene::LightSource, const scene::WorldTransform>(
        [&lights](const scene::LightSource& source, const scene::WorldTransform& place)
        { lights.push_back(placedLight(source.light, place.matrix())); });
    return lights;
}

void chooseShadowLight(scene::Scene& scene, scene::Entity light)
{
    scene.world().each<scene::LightSource>([light](scene::Entity entity, scene::LightSource& source)
                                           { source.light.castsShadow = entity == light; });
}

bool chooseShadowLight(scene::Scene& scene, std::string_view name)
{
    scene::Entity chosen;
    scene.world().each<const scene::LightSource>(
        [&chosen, name](scene::Entity entity, const scene::LightSource& source)
        {
            if (!chosen.isValid() && source.light.type == assets::LightType::Spot &&
                source.light.name == name)
            {
                chosen = entity;
            }
        });
    if (!chosen.isValid())
    {
        return false;
    }
    chooseShadowLight(scene, chosen);
    return true;
}

scene::Entity addLight(scene::Scene& scene, const import::PlacedLight& light)
{
    LightPlacement placement;
    placement.position = math::Vec3(light.position[0], light.position[1], light.position[2]);
    const math::Vec3 direction(light.direction[0], light.direction[1], light.direction[2]);
    if (glm::length(direction) > 0.0f)
    {
        turnTowards(placement, glm::normalize(direction));
    }
    scene::EntityDesc desc;
    desc.name = light.light.name;
    desc.transform = lightTransform(placement);
    const scene::Entity entity = scene.createEntity(desc);
    scene.world().add(entity, scene::LightSource(light.light));
    return entity;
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

} // namespace kay::sandbox
