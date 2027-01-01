// SPDX-License-Identifier: MIT
#include "kay/scene/Scene.h"

#include <algorithm>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"

namespace kay::scene
{

Scene::Scene()
{
    m_world.registerComponent<WorldTransform>("WorldTransform");
    m_world.registerComponent<Name>("Name");
    m_world.registerComponent<MeshInstance>("MeshInstance");
    m_world.registerComponent<LightSource>("LightSource");
    m_world.registerComponent<Camera>("Camera");
    m_camera = m_world.create();
    m_world.add(m_camera, Name{"Camera"});
    m_world.add(m_camera, Camera{});
}

Entity Scene::createEntity(const EntityDesc& desc)
{
    const Entity entity = m_world.create();
    m_world.add(entity, Name{desc.name});
    m_world.add(entity, Transform(desc.transform));
    WorldTransform place;
    place.m_matrix = desc.transform;
    if (desc.parent.isValid())
    {
        m_world.setParent(entity, desc.parent);
        if (const WorldTransform* const parentPlace = m_world.get<WorldTransform>(desc.parent))
        {
            place.m_matrix = parentPlace->m_matrix * desc.transform;
        }
    }
    place.m_previous = place.m_matrix;
    m_world.add(entity, place);
    return entity;
}

std::vector<Entity> Scene::addAsset(const assets::SceneAsset& asset, const AssetPlacement& placement)
{
    KAY_ASSERT_MSG(!placement.parent.isValid() || m_world.isAlive(placement.parent),
                   "addAsset: the placement's parent is stale");
    std::vector<Entity> entities;
    entities.reserve(asset.nodes.size());
    for (const assets::Node& source : asset.nodes)
    {
        EntityDesc desc;
        desc.name = source.name;
        // A SceneAsset lists parents before their children (import::loadGltf), so the parent already exists.
        if (source.parent != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.parent < entities.size(), "addAsset: a node comes before its parent");
            desc.parent = entities[source.parent];
        }
        else
        {
            desc.parent = placement.parent;
        }
        desc.transform = math::matrixFromColumns(source.localTransform);
        const Entity entity = createEntity(desc);
        entities.push_back(entity);
        if (source.mesh != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.mesh < asset.meshes.size(),
                           "addAsset: a node places a mesh that does not exist");
            m_world.add(entity, MeshInstance(placement.firstMesh + source.mesh,
                                             asset.meshes[source.mesh].bounds, source.lightmap));
        }
        if (source.light != assets::kNoIndex)
        {
            KAY_ASSERT_MSG(source.light < asset.lights.size(),
                           "addAsset: a node places a light that does not exist");
            m_world.add(entity, LightSource(asset.lights[source.light]));
        }
    }
    if (!asset.cells.empty())
    {
        const WorldTransform* const parentPlace = m_world.get<WorldTransform>(placement.parent);
        m_cells.add(asset.cells, asset.portals,
                    parentPlace != nullptr ? parentPlace->m_matrix : math::Mat4(1.0f));
        m_cellsChanged = true;
    }
    return entities;
}

void Scene::updateTransforms()
{
    KAY_PROFILE_ZONE("Update transforms");
    ComponentStore<Transform>& transforms = m_world.store<Transform>();
    ComponentStore<WorldTransform>& places = m_world.store<WorldTransform>();
    for (const Entity entity : m_moved)
    {
        if (WorldTransform* const place = places.find(entity)) // it may have been destroyed since
        {
            place->m_previous = place->m_matrix;
            place->m_moved = false;
        }
    }
    m_moved.clear();

    m_changed.clear();
    m_world.each<const Transform>(
        [this](Entity entity, const Transform& transform)
        {
            if (transform.m_changed)
            {
                m_changed.push_back(entity);
            }
        });
    matchWorldTransforms();
    for (const Entity entity : m_changed)
    {
        if (!transforms.find(entity)->m_changed)
        {
            continue; // computed with the branch of an ancestor
        }
        // From the highest entity above it that has changed too, so that each is computed once.
        Entity top = entity;
        for (Entity above = m_world.parent(entity); above.isValid(); above = m_world.parent(above))
        {
            const Transform* const transform = transforms.find(above);
            if (transform == nullptr)
            {
                break; // what depends on it does not move with what is above it
            }
            top = transform->m_changed ? above : top;
        }
        updateBranch(top);
    }
    if (!m_cells.isEmpty())
    {
        updateCells();
    }
}

void Scene::matchWorldTransforms()
{
    ComponentStore<Transform>& transforms = m_world.store<Transform>();
    const ComponentStore<WorldTransform>& places = m_world.store<WorldTransform>();
    for (const Entity entity : m_changed) // a new Transform is always among them
    {
        if (!places.contains(entity))
        {
            m_world.add(entity, WorldTransform{});
        }
    }
    if (places.size() == transforms.size())
    {
        return;
    }
    // Every Transform has its WorldTransform: those left over belong to entities that have lost theirs. Their
    // children are now relative to the scene.
    std::vector<Entity> left;
    for (const Entity entity : places.entities())
    {
        if (!transforms.contains(entity))
        {
            left.push_back(entity);
        }
    }
    const ComponentStore<Hierarchy>& hierarchy = m_world.store<Hierarchy>();
    for (const Entity entity : left)
    {
        m_world.remove<WorldTransform>(entity);
        const Hierarchy* const links = hierarchy.find(entity);
        for (Entity child = links != nullptr ? links->firstChild() : Entity{}; child.isValid();
             child = hierarchy.find(child)->nextSibling())
        {
            Transform* const transform = transforms.find(child);
            if (transform != nullptr && !transform->m_changed)
            {
                transform->m_changed = true;
                m_changed.push_back(child);
            }
        }
    }
}

void Scene::updateBranch(Entity top)
{
    ComponentStore<Transform>& transforms = m_world.store<Transform>();
    ComponentStore<WorldTransform>& places = m_world.store<WorldTransform>();
    const ComponentStore<Hierarchy>& hierarchy = m_world.store<Hierarchy>();
    const auto update = [&](Entity entity, Transform& transform, const WorldTransform* parentPlace)
    {
        WorldTransform* const place = places.find(entity);
        KAY_ASSERT_MSG(place != nullptr, "Scene: a WorldTransform was removed by hand");
        const math::Mat4 matrix =
            parentPlace != nullptr ? parentPlace->m_matrix * transform.m_matrix : transform.m_matrix;
        place->m_previous = place->m_placed ? place->m_matrix : matrix; // a new entity has not moved
        place->m_matrix = matrix;
        place->m_placed = true;
        place->m_moved = true;
        transform.m_changed = false;
        m_moved.push_back(entity);
        return place;
    };

    // m_branch holds the children still to compute: the first of each parent, with where the parent is.
    const Hierarchy* const topLinks = hierarchy.find(top);
    const WorldTransform* const above = topLinks != nullptr ? places.find(topLinks->parent()) : nullptr;
    const WorldTransform* const topPlace = update(top, *transforms.find(top), above);
    if (topLinks != nullptr)
    {
        m_branch.emplace_back(topLinks->firstChild(), topPlace);
    }
    while (!m_branch.empty())
    {
        const auto [firstChild, parentPlace] = m_branch.back();
        m_branch.pop_back();
        for (Entity child = firstChild; child.isValid();)
        {
            const Hierarchy& links = *hierarchy.find(child);
            // Without a Transform it is nowhere, and its children, relative to the scene, stay where they
            // are.
            if (Transform* const transform = transforms.find(child))
            {
                const WorldTransform* const place = update(child, *transform, parentPlace);
                if (links.firstChild().isValid())
                {
                    m_branch.emplace_back(links.firstChild(), place);
                }
            }
            child = links.nextSibling();
        }
    }
}

void Scene::updateCells()
{
    KAY_PROFILE_ZONE("Update cells");
    ComponentStore<MeshInstance>& instances = m_world.store<MeshInstance>();
    const auto findCells = [this](MeshInstance& instance, const WorldTransform& place)
    {
        m_cells.findCells(math::transform(place.m_matrix, instance.m_bounds), instance.m_cells);
        instance.m_placed = true;
    };
    if (m_cellsChanged || instances.version() != m_instancesVersion)
    {
        m_world.each<MeshInstance, const WorldTransform>(
            [&](MeshInstance& instance, const WorldTransform& place)
            {
                if (m_cellsChanged || !instance.m_placed || place.m_moved)
                {
                    findCells(instance, place);
                }
            });
        m_instancesVersion = instances.version();
    }
    else
    {
        const ComponentStore<WorldTransform>& places = m_world.store<WorldTransform>();
        for (const Entity entity : m_moved)
        {
            if (MeshInstance* const instance = instances.find(entity))
            {
                findCells(*instance, *places.find(entity));
            }
        }
    }
    // All of them: their range can change at any time.
    m_world.each<LightSource, const WorldTransform>(
        [this](LightSource& source, const WorldTransform& place)
        {
            const f32 range = source.light.type == assets::LightType::Directional
                                  ? 0.0f
                                  : std::max(source.light.range, 0.0f);
            if (range == source.m_cellRange && !place.m_moved && !m_cellsChanged)
            {
                return;
            }
            source.m_cellRange = range;
            source.m_cells.clear();
            if (range > 0.0f)
            {
                m_cells.findCells(math::Sphere{math::Vec3(place.m_matrix[3]), range}, source.m_cells);
            }
        });
    m_cellsChanged = false;
}

u64 Scene::systemMemoryBytes() const
{
    u64 bytes = m_world.systemMemoryBytes() + m_cells.systemMemoryBytes() + heapBytes(m_moved) +
                heapBytes(m_changed) + heapBytes(m_branch);
    m_world.each<const Name>([&bytes](const Name& name) { bytes += heapBytes(name.text); });
    m_world.each<const MeshInstance>([&bytes](const MeshInstance& instance)
                                     { bytes += heapBytes(instance.m_cells); });
    m_world.each<const LightSource>([&bytes](const LightSource& source)
                                    { bytes += heapBytes(source.light.name) + heapBytes(source.m_cells); });
    return bytes;
}

} // namespace kay::scene
