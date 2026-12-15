// SPDX-License-Identifier: MIT
#include "SceneSetup.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "SceneLights.h"
#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SphereGrid.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/scene/Camera.h"

namespace kay::sandbox
{
namespace
{

// The field of view the sphere grid is seen with.
constexpr f32 kSphereGridFov = math::radians(20.0f);

// The cube (assets::makeCube) as a scene asset, as if it came from a glTF file: one mesh with one part, a
// material with `checker` as its base color, and a node at the origin. It goes to the GPU and into the scene
// the way a room does.
[[nodiscard]] assets::SceneAsset makeCubeAsset(assets::Image checker)
{
    const assets::Mesh cube = assets::makeCube(1.0f);
    assets::SceneAsset asset;
    assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "Cube";
    mesh.vertices = cube.vertices;
    mesh.indices.assign(cube.indices.begin(), cube.indices.end());
    assets::MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size());
    part.material = 0;
    mesh.parts.push_back(part);

    assets::Material& material = asset.materials.emplace_back();
    material.name = "Checker";
    material.baseColorTexture = 0;
    material.metallicFactor = 0.0f; // glTF's default is 1: a metal
    material.roughnessFactor = 0.8f;
    asset.images.push_back(assets::SceneImage{"checker.png", std::move(checker)});

    assets::Node& node = asset.nodes.emplace_back();
    node.name = "Cube";
    constexpr std::array<f32, 16> kIdentity = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                               0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    node.localTransform = kIdentity;
    node.worldTransform = kIdentity;
    node.mesh = 0;
    return asset;
}

// Moves the lights of `asset` out of it.
[[nodiscard]] std::vector<assets::PlacedLight> takeLights(assets::SceneAsset& asset)
{
    std::vector<assets::PlacedLight> lights = placedLights(asset);
    for (assets::Node& node : asset.nodes)
    {
        node.light = assets::kNoIndex;
    }
    asset.lights.clear();
    return lights;
}

// setUpScene for the glTF file in `path`.
[[nodiscard]] std::optional<SceneSetup> setUpSceneFile(const std::filesystem::path& path)
{
    std::optional<assets::SceneAsset> asset = assets::loadGltf(path);
    if (!asset)
    {
        return std::nullopt; // loadGltf has logged why
    }
    SceneSetup setup;
    setup.asset = std::move(*asset);
    setup.lights = takeLights(setup.asset);
    setup.name = toUtf8String(path.filename());
    setup.fromFile = true;

    const std::filesystem::path lightsFile = lightsPath(path);
    std::error_code error;
    if (std::filesystem::exists(lightsFile, error))
    {
        std::optional<assets::SceneAsset> lights = assets::loadGltf(lightsFile);
        if (!lights)
        {
            return std::nullopt; // loadGltf has logged why
        }
        setup.lights = takeLights(*lights);
        logInfo("Scene lights: the {} of {}", setup.lights.size(), toUtf8String(lightsFile));
    }

    const Bounds bounds = sceneBounds(setup.asset);
    setup.start = startingView(bounds, scene::Camera{}.verticalFov);
    logInfo("Scene bounds from ({:.2f}, {:.2f}, {:.2f}) to ({:.2f}, {:.2f}, {:.2f}) m; the camera starts at "
            "({:.2f}, {:.2f}, {:.2f})",
            bounds.min.x, bounds.min.y, bounds.min.z, bounds.max.x, bounds.max.y, bounds.max.z,
            setup.start.position.x, setup.start.position.y, setup.start.position.z);
    return setup;
}

} // namespace

void Bounds::add(const math::Vec3& point)
{
    if (empty)
    {
        min = point;
        max = point;
        empty = false;
        return;
    }
    min = glm::min(min, point);
    max = glm::max(max, point);
}

std::filesystem::path resolveScenePath(std::string_view argument, const std::filesystem::path& scenesFolder)
{
    const std::filesystem::path given(argument);
    std::error_code error;
    if (std::filesystem::is_regular_file(given, error))
    {
        return given;
    }
    return scenesFolder / given;
}

Bounds sceneBounds(const assets::SceneAsset& asset)
{
    // The box of each mesh in its own space, computed once even when several nodes use the mesh.
    std::vector<Bounds> meshBounds(asset.meshes.size());
    for (usize mesh = 0; mesh < asset.meshes.size(); ++mesh)
    {
        for (const assets::MeshVertex& vertex : asset.meshes[mesh].vertices)
        {
            meshBounds[mesh].add(math::Vec3(vertex.position[0], vertex.position[1], vertex.position[2]));
        }
    }

    Bounds bounds;
    for (const assets::Node& node : asset.nodes)
    {
        if (node.mesh == assets::kNoIndex || node.mesh >= meshBounds.size() || meshBounds[node.mesh].empty)
        {
            continue;
        }
        const Bounds& local = meshBounds[node.mesh];
        const math::Mat4 world = math::matrixFromColumns(node.worldTransform);
        for (u32 corner = 0; corner < 8; ++corner)
        {
            const math::Vec3 point((corner & 1) != 0 ? local.max.x : local.min.x,
                                   (corner & 2) != 0 ? local.max.y : local.min.y,
                                   (corner & 4) != 0 ? local.max.z : local.min.z);
            bounds.add(math::Vec3(world * math::Vec4(point, 1.0f)));
        }
    }
    return bounds;
}

StartingView startingView(const Bounds& bounds, f32 verticalFov)
{
    StartingView view;
    view.verticalFov = verticalFov;
    if (bounds.empty)
    {
        return view;
    }
    const math::Vec3 center = bounds.center();
    const math::Vec3 size = bounds.size();
    if (size.x >= kMinWalkableSize && size.y >= kMinWalkableSize && size.z >= kMinWalkableSize)
    {
        const math::Vec3 along =
            size.z >= size.x ? math::Vec3(0.0f, 0.0f, -1.0f) : math::Vec3(-1.0f, 0.0f, 0.0f);
        view.position = center;
        view.target = center + along;
        return view;
    }
    // The sphere around the box fits the vertical field of view; the horizontal one is wider on a screen
    // in landscape.
    const f32 radius = std::max(glm::length(size) * 0.5f, 0.01f);
    const f32 distance = radius / std::sin(verticalFov * 0.5f);
    const math::Vec3 direction = glm::normalize(math::Vec3(1.0f, 0.8f, 1.5f));
    view.position = center + direction * distance;
    view.target = center;
    return view;
}

StartingView frontView(const Bounds& bounds, f32 verticalFov)
{
    StartingView view;
    view.verticalFov = verticalFov;
    if (bounds.empty)
    {
        return view;
    }
    constexpr f32 kMargin = 1.1f;
    const math::Vec3 size = bounds.size();
    const f32 toFrontFace = kMargin * size.y * 0.5f / std::tan(verticalFov * 0.5f);
    view.target = bounds.center();
    view.position = view.target + math::Vec3(0.0f, 0.0f, size.z * 0.5f + toFrontFace);
    return view;
}

std::optional<SceneSetup> setUpScene(std::string_view argument, const std::filesystem::path& contentFolder,
                                     const std::filesystem::path& sourceFolder)
{
    if (argument.empty())
    {
        std::optional<assets::Image> checker = assets::loadImage(contentFolder / "textures" / "checker.png");
        if (!checker)
        {
            return std::nullopt; // loadImage has logged why
        }
        SceneSetup setup;
        setup.asset = makeCubeAsset(std::move(*checker));
        setup.name = "cube";
        // From here it shows its front, right and top faces.
        setup.start.position = math::Vec3(1.6f, 1.3f, 2.4f);
        setup.start.target = math::Vec3(0.0f);
        return setup;
    }
    if (argument == kSphereGridName)
    {
        SceneSetup setup;
        setup.asset = assets::makeSphereGrid();
        setup.lights = takeLights(setup.asset);
        setup.name = kSphereGridName;
        setup.start = frontView(sceneBounds(setup.asset), kSphereGridFov);
        return setup;
    }
    const std::filesystem::path scenesFolder = contentFolder / "scenes";
    const std::filesystem::path path = resolveScenePath(argument, scenesFolder);
    std::optional<SceneSetup> setup = setUpSceneFile(path);
    if (setup)
    {
        setup->lightsSavePaths = lightsSavePaths(path, scenesFolder, sourceFolder / "scenes");
    }
    return setup;
}

} // namespace kay::sandbox
