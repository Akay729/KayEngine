// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Entity.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"

namespace kay::editor
{

class LightmapLibrary;
class ModelLibrary;

// Around all the meshes of a scene, where the last Scene::updateTransforms has them; empty without any.
[[nodiscard]] math::Aabb meshBounds(const scene::Scene& scene);

// The level as the engine draws it: a scene with an entity for each node. The level is what counts, and the
// scene follows it.
class LevelScene
{
public:
    LevelScene();

    // Brings the scene up to date with the level, in which anything may have changed since the last call.
    // What has only moved, or has another light or name, changes where it is; with nodes, parents, meshes or
    // cells that come and go the scene is made again, and its entities are others. A mesh that the library
    // does not have is not drawn. Then it places the entities (Scene::updateTransforms).
    void update(const scene::Level& level, const ModelLibrary& library, const LightmapLibrary& lightmaps);

    [[nodiscard]] scene::Scene& scene() { return *m_scene; }
    [[nodiscard]] const scene::Scene& scene() const { return *m_scene; }
    // The camera of the editor, which stays when the scene is made again: the reference does not.
    [[nodiscard]] scene::Camera& camera() { return m_scene->camera(); }

    // The entity of a node; invalid when there is none.
    [[nodiscard]] scene::Entity entity(u32 node) const;
    // The node of the entity with this index (render::RenderInstance::id); 0 when there is none.
    [[nodiscard]] u32 nodeOf(u32 entityIndex) const;
    // Around all the meshes, in the world; empty without any.
    [[nodiscard]] math::Aabb bounds() const { return meshBounds(*m_scene); }
    // How many times the scene has been made again.
    [[nodiscard]] u32 generation() const { return m_generation; }

private:
    [[nodiscard]] bool hasSameParts(const scene::Level& level, const ModelLibrary& library,
                                    const LightmapLibrary& lightmaps) const;
    void rebuild(const scene::Level& level, const ModelLibrary& library, const LightmapLibrary& lightmaps);

    std::unique_ptr<scene::Scene> m_scene; // never null
    scene::Level m_level;                  // the one that the scene shows, without its models and settings
    u32 m_libraryGeneration = 0;
    u32 m_lightmapGeneration = 0;
    std::vector<scene::Entity> m_entities;    // of each node, in their order
    std::unordered_map<u32, usize> m_indices; // of the nodes, by id
    std::unordered_map<u32, u32> m_nodes;     // their ids, by the index of the entity
    u32 m_generation = 0;
};

// A mesh of a node, a light... as `level` has them, added to `scene`: an entity for each node, in their
// order, and the cells. Who plays the level in the editor has a scene of its own, made in the same way.
std::vector<scene::Entity> addLevel(scene::Scene& scene, const scene::Level& level,
                                    const ModelLibrary& library, const LightmapLibrary& lightmaps);

// Where the camera starts: where the level says that who plays starts (LevelNode::start), at the height of
// their eyes; without such a node inside `bounds`, those of what the level has, when one can walk there,
// otherwise in front of them.
void placeCamera(scene::Camera& camera, const scene::Level& level, const scene::Scene& scene,
                 const std::vector<scene::Entity>& entities, const math::Aabb& bounds);

} // namespace kay::editor
