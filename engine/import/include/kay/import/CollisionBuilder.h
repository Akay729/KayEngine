// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/Surface.h"

namespace kay::import
{

// How far the surface for the collisions may be from the one that is drawn, on average: this many meters in
// the scene, or this fraction of the longest side of the mesh when it is less. A centimeter is less than a
// foot notices on a floor, and a cup of ten keeps its shape. On the furniture of the test room the worst
// point is three centimeters away.
inline constexpr f32 kMaxCollisionError = 0.01f;
inline constexpr f32 kMaxRelativeCollisionError = 0.02f;
// A hull that fills this much of its box becomes the box, which costs less.
inline constexpr f32 kBoxFill = 0.95f;

// Makes the shapes of `mesh` for the physics, from its geometry alone:
// - the surface, for the bodies that never move: its triangles, simplified, those of all its parts together;
// - the solid, for those that move: its convex hull, or its box when they are nearly the same. A flat mesh
//   gets a thin slab.
// What is thinner than the error, such as the cable of a lamp, may go away. The open borders of the mesh,
// such as the sides of a doorway in a wall without thickness, do not move.
//
// When the mesh has shapes made by hand (assets::SceneMesh::collision), both come from them: the surface has
// those triangles as they are. The shapes of a mesh whose triangles have no area are not valid.
//
// `scale` is how much the scene enlarges the mesh (largestScales): some are drawn in centimeters, and their
// nodes make them a hundred times smaller.
//
// `surfaces` says what each part of the mesh is made of (partSurfaces), or is empty. The solid, and the
// shapes made by hand, are of the one with the largest area.
//
// It needs a physics::PhysicsLibrary. The same mesh always gives the same shapes.
[[nodiscard]] physics::MeshShapes buildCollision(const assets::SceneMesh& mesh, f32 scale = 1.0f,
                                                 std::span<const physics::SurfaceId> surfaces = {});

// What each part of `mesh`, one of the scene of `materials`, is made of: assets::Material::surface.
[[nodiscard]] std::vector<physics::SurfaceId> partSurfaces(const assets::SceneMesh& mesh,
                                                           std::span<const assets::Material> materials);

// For each mesh of `asset`, the largest scale that a node gives it on any axis; 1 for those that no node
// uses.
[[nodiscard]] std::vector<f32> largestScales(const assets::SceneAsset& asset);

// The shapes as writeCookedCollision wants them.
[[nodiscard]] assets::CookedCollision saveCollision(const physics::MeshShapes& shapes);

} // namespace kay::import
