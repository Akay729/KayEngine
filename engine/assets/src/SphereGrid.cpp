// SPDX-License-Identifier: MIT
#include "kay/assets/SphereGrid.h"

#include <array>
#include <format>
#include <utility>

#include "kay/assets/Mesh.h"

namespace kay::assets
{
namespace
{

// Enough for a sphere that fills a screen's height in 7 of them: its outline is off by less than a pixel.
constexpr u32 kSlices = 48;
constexpr u32 kStacks = 24;

constexpr f32 kFrontLightIlluminance = 200.0f; // lux
constexpr f32 kSideLightIntensity = 300.0f;    // candela
constexpr std::array<f32, 3> kSideLightPosition = {1.5f, 0.5f, 0.8f};

// Adds a node without a parent, moved by `position` and not turned.
Node& addNode(SceneAsset& asset, std::string name, const std::array<f32, 3>& position)
{
    Node& node = asset.nodes.emplace_back();
    node.name = std::move(name);
    node.localTransform = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f,        1.0f,        0.0f,        0.0f,
                           0.0f, 0.0f, 1.0f, 0.0f, position[0], position[1], position[2], 1.0f};
    node.worldTransform = node.localTransform;
    return node;
}

// The middle column, or row, stands on the axis.
[[nodiscard]] f32 coordinate(u32 index)
{
    return (static_cast<f32>(index) - static_cast<f32>(kSphereGridSide - 1) * 0.5f) * kSphereGridSpacing;
}

} // namespace

SceneAsset makeSphereGrid()
{
    SceneAsset asset;
    const Mesh sphere = makeSphere(kSphereGridRadius, kSlices, kStacks);
    for (u32 row = 0; row < kSphereGridSide; ++row)
    {
        for (u32 column = 0; column < kSphereGridSide; ++column)
        {
            const f32 roughness = sphereGridRoughness(column);
            const f32 metallic = sphereGridMetallic(row);
            const std::string name =
                std::format("Sphere, roughness {:.2f}, metallic {:.2f}", roughness, metallic);
            const auto index = static_cast<u32>(asset.meshes.size());

            Material& material = asset.materials.emplace_back();
            material.name = name;
            material.baseColorFactor = {kSphereGridBaseColor[0], kSphereGridBaseColor[1],
                                        kSphereGridBaseColor[2], 1.0f};
            material.metallicFactor = metallic;
            material.roughnessFactor = roughness;

            // A part names its material, so each sphere has a mesh of its own.
            SceneMesh& mesh = asset.meshes.emplace_back();
            mesh.name = name;
            mesh.vertices = sphere.vertices;
            mesh.indices.assign(sphere.indices.begin(), sphere.indices.end());
            MeshPart part;
            part.indexCount = static_cast<u32>(mesh.indices.size());
            part.material = index;
            part.bounds = sphere.bounds;
            mesh.parts.push_back(part);
            mesh.bounds = sphere.bounds;

            addNode(asset, name, {coordinate(column), coordinate(row), 0.0f}).mesh = index;
        }
    }

    Light front;
    front.name = "Front light";
    front.type = LightType::Directional;
    front.intensity = kFrontLightIlluminance;
    Light side;
    side.name = "Side light";
    side.type = LightType::Point;
    side.intensity = kSideLightIntensity;
    // A light shines along the -Z axis of its node: a node that is not turned is right for both. The position
    // of a directional light does not matter: it only says where to look for it.
    addNode(asset, front.name, {0.0f, 0.0f, 2.0f}).light = static_cast<u32>(asset.lights.size());
    asset.lights.push_back(std::move(front));
    addNode(asset, side.name, kSideLightPosition).light = static_cast<u32>(asset.lights.size());
    asset.lights.push_back(std::move(side));
    return asset;
}

} // namespace kay::assets
