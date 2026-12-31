// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/physics/Surface.h"

namespace kay::physics
{

// What a body is made of, for the collisions: not what is drawn, but something close to it and much simpler.
// A shape does not change once it is made; a copy is the same shape, not another one, and many bodies can
// share it. Its space is that of the object: the body is at its origin, wherever its center of mass is. It is
// made of one `surface`, or of one for each triangle of a mesh: who touches it learns which.
//
// The functions need a PhysicsLibrary, and may be called from several threads.
class CollisionShape
{
public:
    // No shape: what a function that fails leaves.
    CollisionShape();
    ~CollisionShape();
    CollisionShape(const CollisionShape&);
    CollisionShape& operator=(const CollisionShape&);
    CollisionShape(CollisionShape&&) noexcept;
    CollisionShape& operator=(CollisionShape&&) noexcept;

    // The smallest half side of a box, in meters: a flat one, such as that of a sheet of paper, is made this
    // thick.
    static constexpr f32 kMinHalfExtent = 0.0025f;

    [[nodiscard]] static CollisionShape box(const math::Vec3& halfExtents,
                                            const math::Vec3& center = math::Vec3(0.0f),
                                            SurfaceId surface = SurfaceId::None);
    [[nodiscard]] static CollisionShape sphere(f32 radius, SurfaceId surface = SurfaceId::None);
    // Standing along Y: two half spheres and the cylinder of `halfHeight` * 2 between them.
    [[nodiscard]] static CollisionShape capsule(f32 radius, f32 halfHeight,
                                                SurfaceId surface = SurfaceId::None);
    // The smallest convex shape around `points`, solid, for the objects that move. It has 256 corners at
    // most, and a point may stay outside by `tolerance`, in meters: the larger it is, the fewer they are.
    // nullopt, after logging why, when the points have no volume.
    [[nodiscard]] static std::optional<CollisionShape> convexHull(std::span<const math::Vec3> points,
                                                                  f32 tolerance = 0.001f,
                                                                  SurfaceId surface = SurfaceId::None);
    // The triangles as they are, three indices each, counterclockwise as seen from outside: a surface without
    // a volume, for what never moves. The bodies that move touch only its outer side; the queries see both.
    // `surfaces` has one for each triangle, or none at all. nullopt, after logging why, when no triangle has
    // an area.
    [[nodiscard]] static std::optional<CollisionShape> mesh(std::span<const math::Vec3> positions,
                                                            std::span<const u32> indices,
                                                            std::span<const SurfaceId> surfaces = {});

    // The same shape stretched along its axes, sharing its data; a negative factor mirrors it. nullopt, after
    // logging why, for a factor of 0, and for a sphere or a capsule that would not stay one.
    [[nodiscard]] std::optional<CollisionShape> scaled(const math::Vec3& factors) const;

    // False for no shape.
    [[nodiscard]] bool isValid() const { return m_impl != nullptr; }
    explicit operator bool() const { return isValid(); }
    // Whether a body that moves can have it: false for a mesh.
    [[nodiscard]] bool canMove() const;
    [[nodiscard]] math::Aabb bounds() const;
    // Those of a mesh, or of the faces of a box or of a hull; 0 for the round shapes.
    [[nodiscard]] u32 triangleCount() const;
    [[nodiscard]] u64 memoryBytes() const;
    // Cubic meters; 0 for a mesh.
    [[nodiscard]] f32 volume() const;

    // Adds the shape to `bytes`, in the binary format of Jolt: reading it back costs much less than making it
    // again.
    void save(std::vector<std::byte>& bytes) const;
    // Reads what save wrote. The bytes must be those: check them first with a hash (assets::CookedReader
    // does), since Jolt trusts them. nullopt, after logging why, when they end too soon or are not a shape.
    [[nodiscard]] static std::optional<CollisionShape> load(std::span<const std::byte> bytes);
    // Of what save writes: it changes with the version of Jolt, and a file of another one cannot be read.
    [[nodiscard]] static u32 formatVersion();

    struct Impl; // Jolt's shape: for the files of this module

private:
    friend class PhysicsWorld;
    explicit CollisionShape(std::shared_ptr<const Impl> impl);

    std::shared_ptr<const Impl> m_impl;
};

// The two shapes of a mesh that is drawn. Neither is valid for one without a surface, such as the lines of a
// drawing.
struct MeshShapes
{
    CollisionShape surface; // its triangles, for the objects that never move
    CollisionShape solid;   // a box or a convex hull around it, for those that do
};

} // namespace kay::physics
