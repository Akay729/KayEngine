// SPDX-License-Identifier: MIT
#include "kay/math/Bounds.h"

#include <glm/common.hpp>

namespace kay::math
{
namespace
{

// The plane of the points where a x + b y + c z + d is 0, with the positive side in front; `equation` is
// (a, b, c, d).
[[nodiscard]] Plane planeFromEquation(const Vec4& equation)
{
    const Vec3 normal(equation);
    const f32 length = glm::length(normal);
    return Plane{normal / length, equation.w / length};
}

} // namespace

void Aabb::expand(const Vec3& point)
{
    // With the point as the second argument a NaN loses the comparison, and the box stays as it is.
    min = glm::min(min, point);
    max = glm::max(max, point);
}

void Aabb::merge(const Aabb& other)
{
    min = glm::min(min, other.min);
    max = glm::max(max, other.max);
}

Aabb transform(const Mat4& matrix, const Aabb& box)
{
    if (box.isEmpty())
    {
        return box;
    }
    // A corner of the box is on each axis at its minimum or at its maximum, which moves it along a column of
    // the matrix, whatever it does on the other axes: for each of the three the lowest point of the result
    // takes the smaller of the two products, and the highest the larger.
    const Vec3 origin(matrix[3]);
    Aabb result{origin, origin};
    for (Mat4::length_type axis = 0; axis < 3; ++axis)
    {
        const Vec3 column(matrix[axis]);
        const Vec3 atMin = column * box.min[axis];
        const Vec3 atMax = column * box.max[axis];
        result.min += glm::min(atMin, atMax);
        result.max += glm::max(atMin, atMax);
    }
    return result;
}

Frustum Frustum::fromViewProjection(const Mat4& clipFromWorld)
{
    // A point is in the image when -w <= x <= w, -w <= y <= w and, with reversed Z, z <= w: x, y, z and w are
    // the products of the point with the rows of the matrix, so each inequality is the equation of a plane
    // (Gribb and Hartmann, "Fast Extraction of Viewing Frustum Planes from the World-View-Projection Matrix",
    // 2001). The last one, z >= 0, is the far plane: at infinity, where there is nothing to discard.
    const Mat4 rows = glm::transpose(clipFromWorld);
    Frustum frustum;
    frustum.planes = {planeFromEquation(rows[3] + rows[0]), planeFromEquation(rows[3] - rows[0]),
                      planeFromEquation(rows[3] + rows[1]), planeFromEquation(rows[3] - rows[1]),
                      planeFromEquation(rows[3] - rows[2])};
    return frustum;
}

bool Frustum::contains(const Vec3& point) const
{
    return intersects(Sphere{point, 0.0f});
}

bool Frustum::intersects(const Aabb& box) const
{
    if (box.isEmpty())
    {
        return false;
    }
    const Vec3 center = box.center();
    const Vec3 halfSize = box.size() * 0.5f;
    for (const Plane& plane : planes)
    {
        // How far the box reaches from its center along the normal: when not even the corner farthest that
        // way gets in front of the plane, the whole box is behind it.
        const f32 reach = glm::dot(halfSize, glm::abs(plane.normal));
        if (plane.distance(center) < -reach)
        {
            return false;
        }
    }
    return true;
}

bool Frustum::intersects(const Sphere& sphere) const
{
    for (const Plane& plane : planes)
    {
        if (plane.distance(sphere.center) < -sphere.radius)
        {
            return false;
        }
    }
    return true;
}

} // namespace kay::math
