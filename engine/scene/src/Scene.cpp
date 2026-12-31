// SPDX-License-Identifier: MIT
#include "kay/scene/Scene.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"

namespace kay::scene
{

const Scene::NodeRecord& Scene::nodeRecord(NodeHandle node) const
{
    const NodeRecord* const record = m_nodes.get(node);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale node handle");
    return *record;
}

Scene::NodeRecord& Scene::nodeRecord(NodeHandle node)
{
    NodeRecord* const record = m_nodes.get(node);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale node handle");
    return *record;
}

NodeHandle Scene::createNode(const NodeDesc& desc)
{
    NodeRecord record;
    record.name = desc.name;
    record.parent = desc.parent;
    record.local = desc.localTransform;
    record.world =
        desc.parent.isValid() ? nodeRecord(desc.parent).world * desc.localTransform : desc.localTransform;
    const NodeHandle handle = m_nodes.emplace(std::move(record));
    if (desc.parent.isValid())
    {
        // Looked up again: emplace may have moved the records.
        nodeRecord(desc.parent).children.push_back(handle);
    }
    m_order.push_back(handle);
    return handle;
}

void Scene::destroyNode(NodeHandle node)
{
    if (!m_nodes.contains(node))
    {
        return;
    }
    // The node and its descendants, gathered level by level.
    std::vector<NodeHandle> subtree = {node};
    for (usize i = 0; i < subtree.size(); ++i)
    {
        const std::vector<NodeHandle>& children = nodeRecord(subtree[i]).children;
        subtree.insert(subtree.end(), children.begin(), children.end());
    }
    std::vector<u32> sortedSubtree;
    sortedSubtree.reserve(subtree.size());
    for (const NodeHandle handle : subtree)
    {
        sortedSubtree.push_back(handle.bits());
    }
    std::sort(sortedSubtree.begin(), sortedSubtree.end());
    const auto inSubtree = [&sortedSubtree](NodeHandle handle)
    {
        return std::binary_search(sortedSubtree.begin(), sortedSubtree.end(), handle.bits());
    };

    if (const NodeHandle parentHandle = nodeRecord(node).parent; parentHandle.isValid())
    {
        std::vector<NodeHandle>& siblings = nodeRecord(parentHandle).children;
        siblings.erase(std::remove(siblings.begin(), siblings.end(), node), siblings.end());
    }
    // forEach allows removing the object it is visiting.
    m_meshInstances.forEach(
        [this, &inSubtree](MeshInstanceHandle handle, const MeshInstanceRecord& instance)
        {
            if (inSubtree(instance.node))
            {
                m_meshInstances.remove(handle);
            }
        });
    m_lights.forEach(
        [this, &inSubtree](LightHandle handle, const LightRecord& light)
        {
            if (inSubtree(light.node))
            {
                m_lights.remove(handle);
            }
        });
    m_order.erase(std::remove_if(m_order.begin(), m_order.end(), inSubtree), m_order.end());
    for (const NodeHandle handle : subtree)
    {
        m_nodes.remove(handle);
    }
}

bool Scene::isAlive(NodeHandle node) const
{
    return m_nodes.contains(node);
}

const std::string& Scene::name(NodeHandle node) const
{
    return nodeRecord(node).name;
}

NodeHandle Scene::parent(NodeHandle node) const
{
    return nodeRecord(node).parent;
}

const math::Mat4& Scene::localTransform(NodeHandle node) const
{
    return nodeRecord(node).local;
}

void Scene::setLocalTransform(NodeHandle node, const math::Mat4& transform)
{
    NodeRecord& record = nodeRecord(node);
    record.local = transform;
    record.dirty = true;
}

const math::Mat4& Scene::worldTransform(NodeHandle node) const
{
    return nodeRecord(node).world;
}

const math::Mat4& Scene::previousWorldTransform(NodeHandle node) const
{
    const NodeRecord& record = nodeRecord(node);
    return record.placed ? record.previousWorld : record.world;
}

void Scene::updateTransforms()
{
    KAY_PROFILE_ZONE("Update transforms");
    // Parents come first in m_order, so a parent's `changed` is already up to date when its children are
    // reached.
    bool moved = false;
    for (const NodeHandle handle : m_order)
    {
        NodeRecord& record = nodeRecord(handle);
        const NodeRecord* const parentRecord = record.parent.isValid() ? &nodeRecord(record.parent) : nullptr;
        record.changed = record.dirty || (parentRecord != nullptr && parentRecord->changed);
        moved = moved || record.changed;
        record.previousWorld = record.world;
        if (record.changed)
        {
            record.world = parentRecord != nullptr ? parentRecord->world * record.local : record.local;
        }
        if (!record.placed)
        {
            record.previousWorld = record.world; // a new node has not moved
            record.placed = true;
        }
        record.dirty = false;
    }
    if (!m_cells.isEmpty())
    {
        updateCells(moved);
    }
}

void Scene::updateCells(bool moved)
{
    KAY_PROFILE_ZONE("Update cells");
    if (moved || m_newInstances || m_cellsChanged)
    {
        m_meshInstances.forEach(
            [this](MeshInstanceHandle, MeshInstanceRecord& instance)
            {
                const NodeRecord& placedBy = nodeRecord(instance.node);
                if (!instance.placed || placedBy.changed || m_cellsChanged)
                {
                    m_cells.findCells(math::transform(placedBy.world, instance.bounds), instance.cells);
                    instance.placed = true;
                }
            });
        m_newInstances = false;
    }
    m_lights.forEach(
        [this](LightHandle, LightRecord& light)
        {
            const NodeRecord& placedBy = nodeRecord(light.node);
            const f32 range =
                light.light.type == assets::LightType::Directional ? 0.0f : std::max(light.light.range, 0.0f);
            if (range == light.cellRange && !placedBy.changed && !m_cellsChanged)
            {
                return;
            }
            light.cellRange = range;
            light.cells.clear();
            if (range > 0.0f)
            {
                m_cells.findCells(math::Sphere{math::Vec3(placedBy.world[3]), range}, light.cells);
            }
        });
    m_cellsChanged = false;
}

MeshInstanceHandle Scene::createMeshInstance(NodeHandle node, u32 mesh, const math::Aabb& bounds)
{
    KAY_ASSERT_MSG(m_nodes.contains(node), "createMeshInstance: invalid or stale node handle");
    MeshInstanceRecord record;
    record.node = node;
    record.mesh = mesh;
    record.bounds = bounds;
    m_newInstances = true;
    return m_meshInstances.emplace(std::move(record));
}

void Scene::destroyMeshInstance(MeshInstanceHandle instance)
{
    m_meshInstances.remove(instance);
}

bool Scene::isAlive(MeshInstanceHandle instance) const
{
    return m_meshInstances.contains(instance);
}

NodeHandle Scene::node(MeshInstanceHandle instance) const
{
    const MeshInstanceRecord* const record = m_meshInstances.get(instance);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale mesh instance handle");
    return record->node;
}

u32 Scene::mesh(MeshInstanceHandle instance) const
{
    const MeshInstanceRecord* const record = m_meshInstances.get(instance);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale mesh instance handle");
    return record->mesh;
}

LightHandle Scene::createLight(NodeHandle node, const assets::Light& light)
{
    KAY_ASSERT_MSG(m_nodes.contains(node), "createLight: invalid or stale node handle");
    LightRecord record;
    record.node = node;
    record.light = light;
    return m_lights.emplace(std::move(record));
}

void Scene::destroyLight(LightHandle light)
{
    m_lights.remove(light);
}

bool Scene::isAlive(LightHandle light) const
{
    return m_lights.contains(light);
}

NodeHandle Scene::node(LightHandle light) const
{
    const LightRecord* const record = m_lights.get(light);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale light handle");
    return record->node;
}

assets::Light& Scene::light(LightHandle light)
{
    LightRecord* const record = m_lights.get(light);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale light handle");
    return record->light;
}

const assets::Light& Scene::light(LightHandle light) const
{
    const LightRecord* const record = m_lights.get(light);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale light handle");
    return record->light;
}

std::span<const u32> Scene::cellsOf(MeshInstanceHandle instance) const
{
    const MeshInstanceRecord* const record = m_meshInstances.get(instance);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale mesh instance handle");
    return record->cells;
}

std::span<const u32> Scene::cellsOf(LightHandle light) const
{
    const LightRecord* const record = m_lights.get(light);
    KAY_ASSERT_MSG(record != nullptr, "Scene: invalid or stale light handle");
    return record->cells;
}

std::vector<NodeHandle> Scene::addAsset(const assets::SceneAsset& asset, const AssetPlacement& placement)
{
    KAY_ASSERT_MSG(!placement.parent.isValid() || m_nodes.contains(placement.parent),
                   "addAsset: the placement's parent is stale");
    std::vector<NodeHandle> nodes;
    nodes.reserve(asset.nodes.size());
    for (const assets::Node& source : asset.nodes)
    {
        NodeDesc desc;
        desc.name = source.name;
        // A SceneAsset lists parents before their children (import::loadGltf), so the parent already exists.
        if (source.parent != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.parent < nodes.size(), "addAsset: a node comes before its parent");
            desc.parent = nodes[source.parent];
        }
        else
        {
            desc.parent = placement.parent;
        }
        desc.localTransform = math::matrixFromColumns(source.localTransform);
        const NodeHandle node = createNode(desc);
        nodes.push_back(node);
        if (source.mesh != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.mesh < asset.meshes.size(),
                           "addAsset: a node places a mesh that does not exist");
            static_cast<void>(createMeshInstance(node, placement.firstMesh + source.mesh,
                                                 asset.meshes[source.mesh].bounds));
        }
        if (source.light != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.light < asset.lights.size(),
                           "addAsset: a node places a light that does not exist");
            static_cast<void>(createLight(node, asset.lights[source.light]));
        }
    }
    if (!asset.cells.empty())
    {
        m_cells.add(asset.cells, asset.portals,
                    placement.parent.isValid() ? worldTransform(placement.parent) : math::Mat4(1.0f));
        m_cellsChanged = true;
    }
    return nodes;
}

u64 Scene::systemMemoryBytes() const
{
    u64 bytes = m_nodes.heapBytes() + heapBytes(m_order) + m_meshInstances.heapBytes() +
                m_lights.heapBytes() + m_cells.systemMemoryBytes();
    m_nodes.forEach([&bytes](NodeHandle, const NodeRecord& node)
                    { bytes += heapBytes(node.name) + heapBytes(node.children); });
    m_meshInstances.forEach([&bytes](MeshInstanceHandle, const MeshInstanceRecord& instance)
                            { bytes += heapBytes(instance.cells); });
    m_lights.forEach([&bytes](LightHandle, const LightRecord& light)
                     { bytes += heapBytes(light.light.name) + heapBytes(light.cells); });
    return bytes;
}

} // namespace kay::scene
