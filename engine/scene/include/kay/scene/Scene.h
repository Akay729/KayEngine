// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <string>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Handle.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"
#include "kay/scene/CellGraph.h"

namespace kay::scene
{

struct NodeTag;
struct MeshInstanceTag;
struct LightTag;
// A node of a Scene: a transform in the hierarchy.
using NodeHandle = Handle<NodeTag>;
// A mesh placed by a node.
using MeshInstanceHandle = Handle<MeshInstanceTag>;
// A light placed by a node.
using LightHandle = Handle<LightTag>;

struct NodeDesc
{
    std::string name; // for logs and tools
    // The node it hangs from, which must be alive; invalid: a root of the scene. It cannot change later.
    NodeHandle parent;
    math::Mat4 localTransform{1.0f}; // relative to the parent (to the scene, for a root)
};

// Where Scene::addAsset puts a SceneAsset.
struct AssetPlacement
{
    // The node the asset's roots hang from; invalid: they become roots of the scene.
    NodeHandle parent;
    // Added to the asset's mesh indices to make the mesh numbers of the instances: when the program keeps the
    // meshes of several assets in one list, each asset's start in that list.
    u32 firstMesh = 0;
};

// The world of the game: nodes with transforms in a hierarchy, meshes and lights placed by nodes, and the
// camera. Objects live in plain arrays and are named by handles (core's HandlePool), without an ECS
// (ARCHITECTURE.md §8). render does not know the scene: every frame the program copies what it needs into a
// render::RenderView. Main thread only, like the rest of the engine for now.
//
//     scene::Scene scene;
//     scene.addAsset(*asset);              // the nodes, meshes and lights of a glTF file
//     scene.camera().position = {0.0f, 1.7f, 3.0f};
//     // every frame: move nodes with setLocalTransform, then
//     scene.updateTransforms();
//     // and copy the camera, instances and lights into the RenderView
//
// Using an invalid or stale handle is a programming error (assert), except in destroy* and isAlive.
class Scene
{
public:
    // Nodes.
    //
    // Creates a node; its world transform is computed at once from its parent's current one.
    [[nodiscard]] NodeHandle createNode(const NodeDesc& desc);
    // Destroys the node and everything below it: its descendants, and the instances and lights they place.
    // Their handles become stale. Invalid and stale handles are ignored.
    void destroyNode(NodeHandle node);
    [[nodiscard]] bool isAlive(NodeHandle node) const;
    [[nodiscard]] u32 nodeCount() const { return m_nodes.size(); }
    [[nodiscard]] const std::string& name(NodeHandle node) const;
    // The node it hangs from; invalid for a root.
    [[nodiscard]] NodeHandle parent(NodeHandle node) const;
    [[nodiscard]] const math::Mat4& localTransform(NodeHandle node) const;
    // Changes the transform relative to the parent. The world transforms of the node and of its descendants
    // follow at the next updateTransforms.
    void setLocalTransform(NodeHandle node, const math::Mat4& transform);
    // Relative to the scene, as of the last updateTransforms (or the node's creation).
    [[nodiscard]] const math::Mat4& worldTransform(NodeHandle node) const;
    // The world transform before the last updateTransforms, for how far things moved in a frame (the
    // velocity); for a node created since the one before, its world transform.
    [[nodiscard]] const math::Mat4& previousWorldTransform(NodeHandle node) const;
    // Recomputes the world transforms that changed since the last call: those of the nodes whose local
    // transform was set, and of their descendants; and the cells of what has moved. Call it once per frame,
    // after moving nodes and before reading world transforms and cells.
    void updateTransforms();

    // Mesh instances: a mesh placed by a node. `mesh` is the program's number for the mesh, for example its
    // index in the list of meshes it loaded on the GPU; the scene only passes it on. `bounds` is the box
    // around the mesh, in the space of the node, which says in which cells it is: without one, in none.
    [[nodiscard]] MeshInstanceHandle createMeshInstance(NodeHandle node, u32 mesh,
                                                        const math::Aabb& bounds = {});
    // Invalid and stale handles are ignored.
    void destroyMeshInstance(MeshInstanceHandle instance);
    [[nodiscard]] bool isAlive(MeshInstanceHandle instance) const;
    [[nodiscard]] u32 meshInstanceCount() const { return m_meshInstances.size(); }
    [[nodiscard]] NodeHandle node(MeshInstanceHandle instance) const;
    [[nodiscard]] u32 mesh(MeshInstanceHandle instance) const;

    // Lights: a light placed by a node, shining along the node's -Z axis. Its values (assets::Light: type,
    // color, intensity in candela or lux, range, spot cones) can change at any time through light().
    [[nodiscard]] LightHandle createLight(NodeHandle node, const assets::Light& light);
    // Invalid and stale handles are ignored.
    void destroyLight(LightHandle light);
    [[nodiscard]] bool isAlive(LightHandle light) const;
    [[nodiscard]] u32 lightCount() const { return m_lights.size(); }
    [[nodiscard]] NodeHandle node(LightHandle light) const;
    [[nodiscard]] assets::Light& light(LightHandle light);
    [[nodiscard]] const assets::Light& light(LightHandle light) const;

    // The rooms of the level and the openings between them: those of the assets that have been added. Empty
    // for a scene without them.
    [[nodiscard]] const CellGraph& cells() const { return m_cells; }
    // The cells where an instance is, in order, as of the last updateTransforms: all those its box goes into.
    // None when it is outside of every cell, such as the outer walls of a building, or its size is not known:
    // it can be seen from anywhere.
    [[nodiscard]] std::span<const u32> cellsOf(MeshInstanceHandle instance) const;
    // The cells that a light reaches with its range. None when it is outside of every cell or has no limits,
    // as a directional light: it can light anything.
    [[nodiscard]] std::span<const u32> cellsOf(LightHandle light) const;

    // The camera the frame is seen from.
    [[nodiscard]] Camera& camera() { return m_camera; }
    [[nodiscard]] const Camera& camera() const { return m_camera; }

    // Adds the nodes of `asset`, in its order, with an instance for each node that places a mesh and a light
    // for each node that places one; the materials stay in the asset, with its meshes. Its cells join those
    // of the scene, where the parent is now: they do not follow it, and stay when the nodes are destroyed.
    // Returns the new nodes, one for each of asset.nodes, in the same order. `placement.parent` must be alive
    // when valid.
    std::vector<NodeHandle> addAsset(const assets::SceneAsset& asset, const AssetPlacement& placement = {});

    // The bytes of system memory that the scene holds, those it has reserved included. Not for every frame:
    // it goes through all the nodes.
    [[nodiscard]] u64 systemMemoryBytes() const;

    // Calls fn(MeshInstanceHandle, u32 mesh, const math::Mat4& world) for every mesh instance, with the world
    // transform of its node.
    template <typename Fn>
    void forEachMeshInstance(Fn&& fn) const
    {
        m_meshInstances.forEach([this, &fn](MeshInstanceHandle handle, const MeshInstanceRecord& instance)
                                { fn(handle, instance.mesh, worldTransform(instance.node)); });
    }
    // Calls fn(LightHandle, const assets::Light&, const math::Mat4& world) for every light, with the world
    // transform of its node.
    template <typename Fn>
    void forEachLight(Fn&& fn) const
    {
        m_lights.forEach([this, &fn](LightHandle handle, const LightRecord& light)
                         { fn(handle, light.light, worldTransform(light.node)); });
    }

private:
    struct NodeRecord
    {
        std::string name;
        NodeHandle parent;
        std::vector<NodeHandle> children;
        math::Mat4 local{1.0f};
        math::Mat4 world{1.0f};
        math::Mat4 previousWorld{1.0f}; // world before the last updateTransforms
        bool placed = false;            // updateTransforms has computed world at least once
        bool dirty = false;             // the local transform changed since the last updateTransforms
        bool changed = false; // working state of updateTransforms: the world transform was recomputed
    };
    struct MeshInstanceRecord
    {
        NodeHandle node;
        u32 mesh = 0;
        math::Aabb bounds; // in the space of the node
        std::vector<u32> cells;
        bool placed = false; // updateCells has found `cells` at least once
    };
    struct LightRecord
    {
        NodeHandle node;
        assets::Light light;
        std::vector<u32> cells;
        f32 cellRange = -1.0f; // the range that `cells` are of, 0 without limits; negative: none yet
    };

    [[nodiscard]] const NodeRecord& nodeRecord(NodeHandle node) const;
    [[nodiscard]] NodeRecord& nodeRecord(NodeHandle node);
    // Finds again the cells of the instances and of the lights that updateTransforms has moved, of the new
    // ones and of the lights that reach farther or less far than before; of all when the cells changed.
    // `moved` is false when no node has: then only the lights are looked at, which can change at any time.
    void updateCells(bool moved);

    HandlePool<NodeRecord, NodeTag> m_nodes;
    // Every live node, parents before children: the order updateTransforms walks. A parent is fixed at
    // creation, and exists before its children, so creation order is such an order.
    std::vector<NodeHandle> m_order;
    HandlePool<MeshInstanceRecord, MeshInstanceTag> m_meshInstances;
    HandlePool<LightRecord, LightTag> m_lights;
    CellGraph m_cells;
    bool m_cellsChanged = false; // since the last updateCells
    bool m_newInstances = false; // some are not `placed` yet
    Camera m_camera;
};

} // namespace kay::scene
