// SPDX-License-Identifier: MIT
#include "SceneSettings.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::cook
{
namespace
{

using assets::kNoIndex;
using assets::Node;

// Calls `change` for each element of `list` with that name. False when there is none.
template <typename T, typename Change>
[[nodiscard]] bool changeAll(std::vector<T>& list, std::string_view name, const Change& change)
{
    bool found = false;
    for (T& element : list)
    {
        if (element.name == name)
        {
            change(element);
            found = true;
        }
    }
    return found;
}

// The only node with that name.
[[nodiscard]] std::optional<u32> findOne(const std::vector<Node>& nodes, std::string_view name)
{
    const auto found = std::ranges::find(nodes, name, &Node::name);
    if (found == nodes.end() || std::ranges::count(nodes, name, &Node::name) > 1)
    {
        return std::nullopt;
    }
    return static_cast<u32>(found - nodes.begin());
}

[[nodiscard]] bool isInside(const std::vector<Node>& nodes, u32 node, u32 ancestor)
{
    while (node != kNoIndex && node != ancestor)
    {
        node = nodes[node].parent;
    }
    return node == ancestor;
}

// The parents before their children, as SceneAsset wants them; the others stay in their order.
void sortParentsFirst(std::vector<Node>& nodes)
{
    std::vector<u32> places(nodes.size(), kNoIndex); // where each one goes
    std::vector<Node> sorted;
    sorted.reserve(nodes.size());
    std::vector<u32> chain;
    for (u32 i = 0; i < nodes.size(); ++i)
    {
        for (u32 node = i; node != kNoIndex && places[node] == kNoIndex; node = nodes[node].parent)
        {
            chain.push_back(node);
        }
        for (; !chain.empty(); chain.pop_back())
        {
            const u32 node = chain.back();
            const u32 parent = nodes[node].parent;
            places[node] = static_cast<u32>(sorted.size());
            sorted.push_back(nodes[node]);
            sorted.back().parent = parent == kNoIndex ? kNoIndex : places[parent];
        }
    }
    nodes = std::move(sorted);
}

// Makes `object.node` a child of `object.to`, without moving it.
[[nodiscard]] bool attach(std::vector<Node>& nodes, const AttachedObject& object)
{
    const std::optional<u32> child = findOne(nodes, object.node);
    const std::optional<u32> parent = findOne(nodes, object.to);
    if (!child || !parent || isInside(nodes, *parent, *child))
    {
        return false;
    }
    const math::Mat4 local = glm::inverse(math::matrixFromColumns(nodes[*parent].worldTransform)) *
                             math::matrixFromColumns(nodes[*child].worldTransform);
    for (u32 i = 0; i < 16; ++i)
    {
        nodes[*child].localTransform[i] = local[static_cast<int>(i / 4)][static_cast<int>(i % 4)];
    }
    nodes[*child].parent = *parent;
    sortParentsFirst(nodes);
    return true;
}

} // namespace

bool applySettings(assets::SceneAsset& scene, const AssetMeta& meta, std::string_view source)
{
    const auto check =
        [source](bool found, std::string_view setting, std::string_view name, std::string_view kind)
    {
        if (!found)
        {
            logError("{}: \"{}\" names '{}', and the scene has no such {}", metaPath(source), setting, name,
                     kind);
        }
        return found;
    };
    for (const TransparentMaterial& correction : meta.transparentMaterials)
    {
        const bool found = changeAll(scene.materials, correction.name,
                                     [&correction](assets::Material& material)
                                     {
                                         material.alphaMode = assets::AlphaMode::Blend;
                                         material.baseColorFactor[3] = correction.alpha;
                                     });
        if (!check(found, "transparentMaterials", correction.name, "material"))
        {
            return false;
        }
    }
    for (const MaterialSurface& surface : meta.surfaces)
    {
        const bool found = changeAll(scene.materials, surface.material, [&surface](assets::Material& material)
                                     { material.surface = surface.surface; });
        if (!check(found, "surfaces", surface.material, "material"))
        {
            return false;
        }
    }
    for (const MovableObject& object : meta.movableObjects)
    {
        bool hasMesh = true;
        const bool found = changeAll(scene.nodes, object.node,
                                     [&object, &hasMesh](Node& node)
                                     {
                                         node.mass = object.mass;
                                         hasMesh = hasMesh && node.mesh != kNoIndex;
                                     });
        if (!check(found && hasMesh, "movableObjects", object.node, "node with a mesh"))
        {
            return false;
        }
    }
    for (const AttachedObject& object : meta.attachedObjects)
    {
        if (!attach(scene.nodes, object))
        {
            logError("{}: \"attachedObjects\" cannot attach '{}' to '{}': the scene must have one node with "
                     "each name, and the second must not follow the first",
                     metaPath(source), object.node, object.to);
            return false;
        }
    }
    return true;
}

} // namespace kay::cook
