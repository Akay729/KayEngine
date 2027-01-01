// SPDX-License-Identifier: MIT
#include "LevelScene.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "LightmapLibrary.h"
#include "ModelLibrary.h"
#include "kay/assets/CookedAssets.h"
#include "kay/core/Log.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace kay::editor
{
namespace
{

constexpr f32 kEyeHeight = 1.7f;       // meters, above the point where one stands
constexpr f32 kMinWalkableSize = 3.0f; // meters, on each side: in anything smaller one does not stand

void setLight(scene::World& world, scene::Entity entity, const scene::LevelNode& node)
{
    if (!node.light)
    {
        world.remove<scene::LightSource>(entity);
        return;
    }
    assets::Light light = *node.light;
    light.name = node.name;
    if (auto* const source = world.get<scene::LightSource>(entity))
    {
        source->light = std::move(light);
    }
    else
    {
        world.add(entity, scene::LightSource(std::move(light)));
    }
}

} // namespace

std::vector<scene::Entity> addLevel(scene::Scene& scene, const scene::Level& level,
                                    const ModelLibrary& library, const LightmapLibrary& lightmaps)
{
    std::vector<scene::Entity> entities;
    entities.reserve(level.nodes.size());
    std::unordered_map<u32, scene::Entity> byId;
    u32 missing = 0;
    for (const scene::LevelNode& node : level.nodes)
    {
        scene::EntityDesc desc;
        desc.name = node.name;
        desc.transform = node.pose().matrix();
        if (const auto parent = byId.find(node.parent); parent != byId.end())
        {
            desc.parent = parent->second;
        }
        const scene::Entity entity = scene.createEntity(desc);
        if (node.mesh.isValid())
        {
            if (const LibraryMesh* const mesh = library.find(node.mesh))
            {
                scene.world().add(entity, scene::MeshInstance(mesh->number, mesh->bounds,
                                                              lightmaps.find(node.id, node.mesh)));
            }
            else
            {
                ++missing;
            }
        }
        setLight(scene.world(), entity, node);
        byId.emplace(node.id, entity);
        entities.push_back(entity);
    }
    if (missing > 0)
    {
        logWarn("{} nodes have a mesh that none of the models of the level has: they are not drawn", missing);
    }
    if (!level.cells.empty())
    {
        // Only the rooms: buildLevel finds the cells that the portals name.
        scene::Level rooms;
        rooms.cells = level.cells;
        rooms.portals = level.portals;
        if (const std::optional<assets::CookedScene> built = scene::buildLevel(rooms, {}, "The level"))
        {
            scene.addAsset(built->asset);
        }
    }
    return entities;
}

LevelScene::LevelScene() : m_scene(std::make_unique<scene::Scene>()) {}

bool LevelScene::hasSameParts(const scene::Level& level, const ModelLibrary& library,
                              const LightmapLibrary& lightmaps) const
{
    return library.generation() == m_libraryGeneration && lightmaps.generation() == m_lightmapGeneration &&
           std::ranges::equal(level.nodes, m_level.nodes,
                              [](const scene::LevelNode& a, const scene::LevelNode& b)
                              { return a.id == b.id && a.parent == b.parent && a.mesh == b.mesh; }) &&
           level.cells == m_level.cells && level.portals == m_level.portals;
}

void LevelScene::rebuild(const scene::Level& level, const ModelLibrary& library,
                         const LightmapLibrary& lightmaps)
{
    const scene::Camera camera = m_scene->camera();
    m_scene = std::make_unique<scene::Scene>();
    m_scene->camera() = camera;
    m_entities = addLevel(*m_scene, level, library, lightmaps);
    m_indices.clear();
    m_nodes.clear();
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        m_indices.emplace(level.nodes[i].id, i);
        m_nodes.emplace(m_entities[i].index(), level.nodes[i].id);
    }
    m_libraryGeneration = library.generation();
    m_lightmapGeneration = lightmaps.generation();
    m_level.nodes = level.nodes;
    m_level.cells = level.cells;
    m_level.portals = level.portals;
    ++m_generation;
}

void LevelScene::update(const scene::Level& level, const ModelLibrary& library,
                        const LightmapLibrary& lightmaps)
{
    if (!hasSameParts(level, library, lightmaps))
    {
        rebuild(level, library, lightmaps);
    }
    else
    {
        scene::World& world = m_scene->world();
        for (usize i = 0; i < level.nodes.size(); ++i)
        {
            const scene::LevelNode& node = level.nodes[i];
            scene::LevelNode& shown = m_level.nodes[i];
            if (node == shown)
            {
                continue;
            }
            if (node.pose() != shown.pose())
            {
                world.get<scene::Transform>(m_entities[i])->set(node.pose().matrix());
            }
            world.get<scene::Name>(m_entities[i])->text = node.name;
            setLight(world, m_entities[i], node);
            shown = node;
        }
    }
    m_scene->updateTransforms();
}

scene::Entity LevelScene::entity(u32 node) const
{
    const auto found = m_indices.find(node);
    return found == m_indices.end() ? scene::Entity{} : m_entities[found->second];
}

u32 LevelScene::nodeOf(u32 entityIndex) const
{
    const auto found = m_nodes.find(entityIndex);
    return found == m_nodes.end() ? 0 : found->second;
}

math::Aabb meshBounds(const scene::Scene& scene)
{
    math::Aabb bounds;
    scene.world().each<const scene::MeshInstance, const scene::WorldTransform>(
        [&bounds](const scene::MeshInstance& mesh, const scene::WorldTransform& world)
        { bounds.merge(math::transform(world.matrix(), mesh.bounds())); });
    return bounds;
}

void placeCamera(scene::Camera& camera, const scene::Level& level, const scene::Scene& scene,
                 const std::vector<scene::Entity>& entities, const math::Aabb& bounds)
{
    const auto start = std::ranges::find(level.nodes, true, &scene::LevelNode::start);
    if (start != level.nodes.end())
    {
        const scene::Entity entity = entities[static_cast<usize>(start - level.nodes.begin())];
        const math::Mat4& world = scene.world().get<scene::WorldTransform>(entity)->matrix();
        camera.position = math::Vec3(world[3]) + math::Vec3(0.0f, kEyeHeight, 0.0f);
        camera.lookAt(camera.position - math::Vec3(world[2]));
        camera.pitch = 0.0f;
        return;
    }
    if (!level.cells.empty())
    {
        const scene::LevelCell& cell = level.cells.front();
        camera.position = (cell.min + cell.max) * 0.5f;
        camera.position.y = std::min(cell.min.y + kEyeHeight, camera.position.y);
        camera.lookAt(camera.position + math::Vec3(0.0f, 0.0f, -1.0f));
        return;
    }
    if (bounds.isEmpty())
    {
        camera.position = math::Vec3(0.0f, kEyeHeight, 5.0f);
        camera.lookAt(math::Vec3(0.0f));
        return;
    }
    const math::Vec3 center = bounds.center();
    const math::Vec3 size = bounds.size();
    if (std::min({size.x, size.y, size.z}) >= kMinWalkableSize)
    {
        camera.position = center;
        camera.lookAt(center +
                      (size.z >= size.x ? math::Vec3(0.0f, 0.0f, -1.0f) : math::Vec3(-1.0f, 0.0f, 0.0f)));
        return;
    }
    // The sphere around the box fits the vertical field of view.
    const f32 distance = std::max(glm::length(size) * 0.5f, 0.01f) / std::sin(camera.verticalFov * 0.5f);
    camera.position = center + glm::normalize(math::Vec3(1.0f, 0.8f, 1.5f)) * distance;
    camera.lookAt(center);
}

} // namespace kay::editor
