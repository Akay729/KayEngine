// SPDX-License-Identifier: MIT
#include "CollisionNodes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "SceneMeshes.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::import
{
namespace
{

using assets::kNoIndex;
using assets::Node;
using assets::SceneAsset;

constexpr std::string_view kSuffix = ".collision";

// The node whose mesh takes the shape: the one called `name`, or the first that places the mesh called so.
// nullptr when there is none.
[[nodiscard]] const Node* findOwner(const SceneAsset& asset, std::string_view name)
{
    const auto byName =
        std::ranges::find_if(asset.nodes, [name](const Node& node) { return node.name == name; });
    if (byName != asset.nodes.end() && byName->mesh != kNoIndex)
    {
        return &*byName;
    }
    const auto byMesh =
        std::ranges::find_if(asset.nodes, [&](const Node& node)
                             { return node.mesh != kNoIndex && asset.meshes[node.mesh].name == name; });
    return byMesh != asset.nodes.end() ? &*byMesh : nullptr;
}

// The triangles of `mesh`, moved by `transform`.
[[nodiscard]] assets::CollisionTriangles movedTriangles(const assets::SceneMesh& mesh,
                                                        const math::Mat4& transform)
{
    assets::CollisionTriangles triangles;
    triangles.positions.reserve(mesh.vertices.size());
    for (const assets::MeshVertex& vertex : mesh.vertices)
    {
        const std::array<f32, 3>& position = vertex.position;
        triangles.positions.emplace_back(transform * math::Vec4(position[0], position[1], position[2], 1.0f));
    }
    triangles.indices = mesh.indices;
    if (glm::determinant(math::Mat3(transform)) < 0.0f)
    {
        // A mirror turns the triangles the other way.
        for (usize first = 0; first + 2 < triangles.indices.size(); first += 3)
        {
            std::swap(triangles.indices[first + 1], triangles.indices[first + 2]);
        }
    }
    return triangles;
}

} // namespace

bool extractCollision(SceneAsset& asset, std::string_view path)
{
    const auto refuse = [path](const Node& node, std::string_view why)
    {
        logError("Cannot load {}: node '{}': {}", path, node.name, why);
        return false;
    };
    std::vector<bool> meshes(asset.meshes.size());
    for (Node& node : asset.nodes)
    {
        const usize at = node.name.rfind(kSuffix);
        if (at == std::string::npos)
        {
            continue;
        }
        const std::string_view rest = std::string_view(node.name).substr(at + kSuffix.size());
        if (!rest.empty())
        {
            if (rest.front() != '.')
            {
                continue; // another word, such as "a.collisions"
            }
            return refuse(node, "a mesh has one shape for the collisions: join its pieces into one object, "
                                "and leave no number after its name");
        }
        if (node.mesh == kNoIndex)
        {
            return refuse(node, "it has no mesh to give its shape");
        }
        const std::string_view name = std::string_view(node.name).substr(0, at);
        const Node* const owner = findOwner(asset, name);
        if (owner == nullptr)
        {
            return refuse(node, std::format("there is no object and no mesh '{}'", name));
        }
        const math::Mat4 ownerWorld = math::matrixFromColumns(owner->worldTransform);
        if (std::abs(glm::determinant(math::Mat3(ownerWorld))) < 1e-12f)
        {
            return refuse(node, std::format("the scale of '{}' makes it flat", owner->name));
        }
        const assets::SceneMesh& shape = asset.meshes[node.mesh];
        assets::CollisionTriangles& collision = asset.meshes[owner->mesh].collision;
        if (!collision.indices.empty())
        {
            return refuse(node, "another object gives the shape of the same mesh");
        }
        if (shape.indices.empty())
        {
            return refuse(node, "its mesh has no triangles");
        }
        collision =
            movedTriangles(shape, glm::inverse(ownerWorld) * math::matrixFromColumns(node.worldTransform));
        meshes[node.mesh] = true;
        node.mesh = kNoIndex;
    }
    removeUnusedMeshes(asset, std::move(meshes));
    return true;
}

} // namespace kay::import
