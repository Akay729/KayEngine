// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/CellGraph.h"
#include "kay/scene/Components.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::scene
{

struct EntityDesc
{
    std::string name; // for logs and tools
    // The entity it depends on, which must be alive; invalid: none.
    Entity parent;
    math::Mat4 transform{1.0f}; // relative to the parent (to the scene, without one)
};

// Where Scene::addAsset puts a SceneAsset.
struct AssetPlacement
{
    // The parent of the asset's roots; invalid: none.
    Entity parent;
    // Added to the asset's mesh indices to make the mesh numbers of the instances: when the program keeps the
    // meshes of several assets in one list, each asset's start in that list.
    u32 firstMesh = 0;
};

// What the game takes place in: a world of entities (World) with the components of Components.h, the cells of
// the level, and the systems that keep them up to date. render does not know the scene: every frame the
// program copies what it needs into a render::RenderView. Main thread only, except the queries of the world
// that run on several.
//
//     scene::Scene scene;
//     scene.addAsset(*asset); // an entity for each node of a glTF file, with its mesh and its light
//     scene.camera().position = {0.0f, 1.7f, 3.0f};
//     // every frame: move entities with Transform::set, then
//     scene.updateTransforms();
//     // and copy the camera, the instances and the lights into the RenderView, with a query for each
class Scene
{
public:
    // Registers the components, and creates the entity of the camera.
    Scene();

    // The entities and their components. A program registers its own types here too.
    [[nodiscard]] World& world() { return m_world; }
    [[nodiscard]] const World& world() const { return m_world; }

    // Creates an entity with a Name, a Transform and, computed at once from where its parent is now, a
    // WorldTransform. One that World::create or a CommandBuffer has made is as good: it only waits for the
    // next updateTransforms to have a WorldTransform.
    [[nodiscard]] Entity createEntity(const EntityDesc& desc);

    // Adds an entity for each node of `asset`, in its order, with a MeshInstance when the node places a mesh
    // and a LightSource when it places a light; the materials stay in the asset, with its meshes. Its cells
    // join those of the scene, where the parent is now: they do not follow it, and stay when the entities are
    // destroyed. Returns the new entities, one for each of asset.nodes, in the same order.
    // `placement.parent` must be alive when valid.
    std::vector<Entity> addAsset(const assets::SceneAsset& asset, const AssetPlacement& placement = {});

    // The system that places the entities. It computes again the WorldTransform of those whose Transform or
    // parent has changed since the last call, and of their descendants, then finds the cells of what has
    // moved. Call it once per frame, after moving entities and before reading where they are. The rest of the
    // scene costs a look at each Transform, to see whether it has changed.
    void updateTransforms();

    // The rooms of the level and the openings between them: those of the assets that have been added. Empty
    // for a scene without them.
    [[nodiscard]] const CellGraph& cells() const { return m_cells; }

    // The camera the frame is seen from: a component of an entity of its own, which must not be destroyed.
    // The reference is valid until another Camera is added to the world or removed.
    [[nodiscard]] Camera& camera() { return *m_world.get<Camera>(m_camera); }
    [[nodiscard]] const Camera& camera() const { return *m_world.get<Camera>(m_camera); }

    // The bytes of system memory that the scene holds, those it has reserved included, without what the
    // components of the program hold on their own. Not for every frame: it goes through all the entities.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    // Gives a WorldTransform to the entities of m_changed that have none, and takes it from those that no
    // longer have a Transform.
    void matchWorldTransforms();
    // Computes the WorldTransform of `top` and of its descendants, and adds them to m_moved.
    void updateBranch(Entity top);
    // Finds again the cells of the instances and of the lights that updateTransforms has moved, of the new
    // ones and of the lights that reach farther or less far than before; of all when the cells changed.
    void updateCells();

    World m_world;
    Entity m_camera;
    CellGraph m_cells;
    bool m_cellsChanged = false; // since the last updateCells
    u64 m_instancesVersion = 0;  // of the store of MeshInstance at the last updateCells
    // Working memory of updateTransforms, kept from frame to frame. m_moved lists the entities whose
    // WorldTransform it has computed: at the next one they are still, until they change again.
    std::vector<Entity> m_moved;
    std::vector<Entity> m_changed;
    std::vector<std::pair<Entity, const WorldTransform*>> m_branch; // see updateBranch
};

} // namespace kay::scene
