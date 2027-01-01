// SPDX-License-Identifier: MIT
// The components that place an entity in a scene and say what is there. The camera is one too (Camera.h), and
// so are the links between an entity and its parent (Hierarchy, in World.h). A Scene registers them all; a
// program adds its own.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::scene
{

// For logs and tools: several entities can have the same one.
struct Name
{
    std::string text;
};

// Where an entity is, relative to its parent, or to the scene when it has none, or one without a Transform.
class Transform
{
public:
    Transform() = default;
    explicit Transform(const math::Mat4& matrix) : m_matrix(matrix) {}

    [[nodiscard]] const math::Mat4& matrix() const { return m_matrix; }
    // The WorldTransform of the entity and of its descendants follows at the next Scene::updateTransforms.
    void set(const math::Mat4& matrix)
    {
        m_matrix = matrix;
        m_changed = true;
    }

private:
    friend class Scene;
    friend class World; // a new parent moves the entity too

    math::Mat4 m_matrix{1.0f};
    bool m_changed = true; // since the last updateTransforms, which has not seen a new one yet
};

// Where an entity is in the scene, as of the last Scene::updateTransforms. The scene gives it to every entity
// that has a Transform, and takes it back; nobody else adds, removes or writes it.
class WorldTransform
{
public:
    WorldTransform() = default;

    [[nodiscard]] const math::Mat4& matrix() const { return m_matrix; }
    // The one before the last updateTransforms, for how far the entity moved in a frame (the velocity). For
    // an entity that was not there yet, the same as matrix().
    [[nodiscard]] const math::Mat4& previous() const { return m_previous; }
    // The last updateTransforms has computed it again.
    [[nodiscard]] bool moved() const { return m_moved; }

private:
    friend class Scene;

    math::Mat4 m_matrix{1.0f};
    math::Mat4 m_previous{1.0f};
    bool m_moved = false;
    bool m_placed = false; // updateTransforms has computed it at least once
};

// A mesh, drawn where the entity is.
class MeshInstance
{
public:
    // `mesh` is the program's number for the mesh, for example its index in the list of meshes it loaded on
    // the GPU; the scene only passes it on. `bounds` is the box around the mesh, in the space of the entity,
    // which says in which cells it is: without one, in none. `lightmap` is who it is in the lightmaps of its
    // level (assets::Node::lightmap), passed on too; 0: it has none.
    explicit MeshInstance(u32 mesh, const math::Aabb& bounds = {}, u32 lightmap = 0)
        : m_bounds(bounds), m_mesh(mesh), m_lightmap(lightmap)
    {
    }

    [[nodiscard]] u32 mesh() const { return m_mesh; }
    [[nodiscard]] u32 lightmap() const { return m_lightmap; }
    [[nodiscard]] const math::Aabb& bounds() const { return m_bounds; }
    // The cells of the level where it is, in order, as of the last updateTransforms: all those its box goes
    // into. None when it is outside of every cell, such as the outer walls of a building, or its size is not
    // known: it can be seen from anywhere.
    [[nodiscard]] std::span<const u32> cells() const { return m_cells; }

private:
    friend class Scene;

    math::Aabb m_bounds;
    std::vector<u32> m_cells;
    u32 m_mesh = 0;
    u32 m_lightmap = 0;
    bool m_placed = false; // the scene has looked for its cells at least once
};

// A light at the origin of the entity, shining along its -Z axis.
class LightSource
{
public:
    explicit LightSource(assets::Light source) : light(std::move(source)) {}

    // Type, color, intensity in candela or lux, range, cones: they can change at any time.
    assets::Light light;

    // The cells of the level that it reaches with its range, as of the last updateTransforms. None when it is
    // outside of every cell or has no limits, as a directional light: it can light anything.
    [[nodiscard]] std::span<const u32> cells() const { return m_cells; }

private:
    friend class Scene;

    std::vector<u32> m_cells;
    f32 m_cellRange = -1.0f; // the range that m_cells are of, 0 without limits; negative: none yet
};

} // namespace kay::scene
