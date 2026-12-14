// SPDX-License-Identifier: MIT
#include "SceneSetup.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace kay::sandbox
{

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
        // Column-major, like math::Mat4.
        math::Mat4 world(1.0f);
        for (usize column = 0; column < 4; ++column)
        {
            for (usize row = 0; row < 4; ++row)
            {
                world[static_cast<math::Mat4::length_type>(column)]
                     [static_cast<math::Mat4::length_type>(row)] = node.worldTransform[column * 4 + row];
            }
        }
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
    if (bounds.empty)
    {
        return StartingView{};
    }
    const math::Vec3 center = bounds.center();
    const math::Vec3 size = bounds.size();
    if (size.x >= kMinWalkableSize && size.y >= kMinWalkableSize && size.z >= kMinWalkableSize)
    {
        const math::Vec3 along =
            size.z >= size.x ? math::Vec3(0.0f, 0.0f, -1.0f) : math::Vec3(-1.0f, 0.0f, 0.0f);
        return StartingView{center, center + along};
    }
    // The sphere around the box fits the vertical field of view; the horizontal one is wider on a screen
    // in landscape.
    const f32 radius = std::max(glm::length(size) * 0.5f, 0.01f);
    const f32 distance = radius / std::sin(verticalFov * 0.5f);
    const math::Vec3 direction = glm::normalize(math::Vec3(1.0f, 0.8f, 1.5f));
    return StartingView{center + direction * distance, center};
}

} // namespace kay::sandbox
