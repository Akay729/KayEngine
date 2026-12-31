// SPDX-License-Identifier: MIT
#pragma once

// Volumes: the boxes and the spheres that stand for what is in the world, and the frustum of a camera, which
// says what the camera can see of them.

#include <array>
#include <limits>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::math
{

// An axis-aligned box, in meters. Empty until something is added to it.
struct Aabb
{
    // Empty, the minimum is above the maximum on every axis: the first point added becomes both.
    Vec3 min{std::numeric_limits<f32>::infinity()};
    Vec3 max{-std::numeric_limits<f32>::infinity()};

    // True until a point, or a box that is not empty, is added. A single point already makes a box, of size
    // 0.
    [[nodiscard]] bool isEmpty() const { return !(min.x <= max.x && min.y <= max.y && min.z <= max.z); }
    // Grows the box to hold `point`. A coordinate that is NaN changes nothing.
    void expand(const Vec3& point);
    // Grows the box to hold `other`; an empty one changes nothing.
    void merge(const Aabb& other);
    // The middle and the length of the sides of a box that is not empty.
    [[nodiscard]] Vec3 center() const { return (min + max) * 0.5f; }
    [[nodiscard]] Vec3 size() const { return max - min; }

    [[nodiscard]] bool operator==(const Aabb& other) const = default;
};

// The smallest axis-aligned box that holds `box` carried by `matrix`, an affine transform (last row 0, 0, 0,
// 1): that of its eight corners, without computing them (Arvo, "Transforming Axis-Aligned Bounding Boxes",
// 1990). Empty for an empty box. When the transform turns the box, the result is larger than the box was.
[[nodiscard]] Aabb transform(const Mat4& matrix, const Aabb& box);

struct Sphere
{
    Vec3 center{0.0f};
    f32 radius = 0.0f; // meters
};

// A plane that divides space in two: the points of the side its normal points to have a positive distance.
struct Plane
{
    Vec3 normal{0.0f, 1.0f, 0.0f}; // unit
    f32 offset = 0.0f;             // the distance of the origin

    // Meters from the plane to `point`, negative behind it.
    [[nodiscard]] f32 distance(const Vec3& point) const { return glm::dot(normal, point) + offset; }

    [[nodiscard]] bool operator==(const Plane& other) const = default;
};

// What a camera sees: the space between the four planes through the sides of its image and beyond its near
// plane. There is no far plane, because the projections of the engine have it at infinity
// (perspectiveReverseZ).
//
// The tests can call visible something that is not, just outside a corner of the frustum, but never the
// opposite: what they discard cannot be seen.
struct Frustum
{
    // Left, right, bottom, top, near. Their normals point inside.
    std::array<Plane, 5> planes;

    // The frustum of the camera whose view and projection are in `clipFromWorld`, the product projection *
    // view with reversed Z. Its planes are in the space the matrix starts from: the world.
    [[nodiscard]] static Frustum fromViewProjection(const Mat4& clipFromWorld);

    [[nodiscard]] bool contains(const Vec3& point) const;
    // False when the whole volume is behind one of the planes. Always false for an empty box.
    [[nodiscard]] bool intersects(const Aabb& box) const;
    [[nodiscard]] bool intersects(const Sphere& sphere) const;
};

} // namespace kay::math
