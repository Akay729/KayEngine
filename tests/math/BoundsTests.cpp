// SPDX-License-Identifier: MIT
// The volumes of kay::math: the box and what a transform does to it, and the frustum of a camera, whose tests
// decide what the passes do not draw. The frustum is checked on a camera whose planes are known, and on
// random cameras and boxes against the definition of what is in the image: clip coordinates, computed here in
// double precision.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

#include <doctest/doctest.h>
#include <glm/ext/matrix_double4x4.hpp>
#include <glm/ext/vector_double4.hpp>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::math::Aabb;
using kay::math::Frustum;
using kay::math::Mat4;
using kay::math::Plane;
using kay::math::Sphere;
using kay::math::Vec3;

constexpr f32 kInfinity = std::numeric_limits<f32>::infinity();
constexpr f32 kNaN = std::numeric_limits<f32>::quiet_NaN();

[[nodiscard]] Aabb box(const Vec3& min, const Vec3& max)
{
    Aabb result;
    result.expand(min);
    result.expand(max);
    return result;
}

[[nodiscard]] std::array<Vec3, 8> cornersOf(const Aabb& bounds)
{
    std::array<Vec3, 8> corners{};
    for (u32 corner = 0; corner < 8; ++corner)
    {
        corners[corner] = Vec3((corner & 1) != 0 ? bounds.max.x : bounds.min.x,
                               (corner & 2) != 0 ? bounds.max.y : bounds.min.y,
                               (corner & 4) != 0 ? bounds.max.z : bounds.min.z);
    }
    return corners;
}

void checkNear(const Vec3& actual, const Vec3& expected, f64 tolerance = 1e-5)
{
    for (Vec3::length_type axis = 0; axis < 3; ++axis)
    {
        CAPTURE(axis);
        CHECK(std::abs(f64{actual[axis]} - f64{expected[axis]}) <= tolerance);
    }
}

// The same numbers on every machine: the distributions of the standard library may differ, the generator not.
class Random
{
public:
    explicit Random(u32 seed) : m_generator(seed) {}

    [[nodiscard]] f32 between(f32 low, f32 high)
    {
        constexpr f64 kRange = 4294967296.0; // of the generator: 2^32
        const f64 unit = static_cast<f64>(m_generator()) / kRange;
        return low + static_cast<f32>(unit) * (high - low);
    }
    [[nodiscard]] Vec3 point(f32 reach)
    {
        const f32 x = between(-reach, reach);
        const f32 y = between(-reach, reach);
        const f32 z = between(-reach, reach);
        return Vec3(x, y, z);
    }
    [[nodiscard]] Vec3 direction()
    {
        for (;;)
        {
            const Vec3 candidate = point(1.0f);
            const f32 length = glm::length(candidate);
            if (length > 0.1f && length <= 1.0f)
            {
                return candidate / length;
            }
        }
    }

private:
    std::mt19937 m_generator;
};

// How deep inside the five limits of the image the point is, one value for each plane of a Frustum, in its
// order: w + x, w - x, w + y, w - y and w - z of the clip coordinates. Negative: outside that one.
[[nodiscard]] std::array<f64, 5> clipDistances(const glm::dmat4& clipFromWorld, const Vec3& point)
{
    const glm::dvec4 clip = clipFromWorld * glm::dvec4(f64{point.x}, f64{point.y}, f64{point.z}, 1.0);
    return {clip.w + clip.x, clip.w - clip.x, clip.w + clip.y, clip.w - clip.y, clip.w - clip.z};
}

constexpr f32 kFov = kay::math::radians(60.0f);
constexpr f32 kNear = 0.1f;

} // namespace

TEST_CASE("math::Aabb: empty until something is added, and as small as what it holds")
{
    Aabb bounds;
    CHECK(bounds.isEmpty());
    bounds.merge(Aabb{});
    CHECK(bounds.isEmpty());

    // One point is a box without a size, not an empty one.
    bounds.expand(Vec3(1.0f, -2.0f, 3.0f));
    CHECK_FALSE(bounds.isEmpty());
    CHECK(bounds.min == Vec3(1.0f, -2.0f, 3.0f));
    CHECK(bounds.max == Vec3(1.0f, -2.0f, 3.0f));
    CHECK(bounds.size() == Vec3(0.0f));

    bounds.expand(Vec3(-1.0f, 4.0f, 3.0f));
    bounds.expand(Vec3(0.0f, 0.0f, 3.0f)); // already inside
    CHECK((bounds == box(Vec3(-1.0f, -2.0f, 3.0f), Vec3(1.0f, 4.0f, 3.0f))));
    CHECK(bounds.center() == Vec3(0.0f, 1.0f, 3.0f));
    CHECK(bounds.size() == Vec3(2.0f, 6.0f, 0.0f));

    // Merging an empty box changes nothing, either way round.
    const Aabb before = bounds;
    bounds.merge(Aabb{});
    CHECK((bounds == before));
    Aabb merged;
    merged.merge(before);
    CHECK((merged == before));
    merged.merge(box(Vec3(0.0f, 0.0f, -5.0f), Vec3(9.0f, 1.0f, -4.0f)));
    CHECK((merged == box(Vec3(-1.0f, -2.0f, -5.0f), Vec3(9.0f, 4.0f, 3.0f))));

    // A coordinate that is not a number changes nothing; the others of the same point count.
    bounds.expand(Vec3(kNaN, 5.0f, kNaN));
    CHECK((bounds == box(Vec3(-1.0f, -2.0f, 3.0f), Vec3(1.0f, 5.0f, 3.0f))));
    Aabb fromNothing;
    fromNothing.expand(Vec3(kNaN, 5.0f, 1.0f));
    CHECK(fromNothing.isEmpty());
}

TEST_CASE("math::transform: the smallest box around the eight corners carried by the matrix")
{
    const Aabb unit = box(Vec3(-1.0f, 0.0f, -0.5f), Vec3(1.0f, 2.0f, 0.5f));
    CHECK((kay::math::transform(Mat4(1.0f), unit) == unit));
    CHECK(kay::math::transform(Mat4(1.0f), Aabb{}).isEmpty());

    // Moved, mirrored and scaled along the axes: the box is the same, carried.
    Mat4 matrix = glm::translate(Mat4(1.0f), Vec3(10.0f, 0.0f, -3.0f));
    matrix = glm::scale(matrix, Vec3(-2.0f, 1.0f, 4.0f));
    Aabb moved = kay::math::transform(matrix, unit);
    checkNear(moved.min, Vec3(8.0f, 0.0f, -5.0f));
    checkNear(moved.max, Vec3(12.0f, 2.0f, -1.0f));
    // Turned by 45 degrees around Y, the box of a square is larger than the square: its diagonal.
    moved = kay::math::transform(glm::rotate(Mat4(1.0f), kay::math::radians(45.0f), Vec3(0.0f, 1.0f, 0.0f)),
                                 box(Vec3(-1.0f), Vec3(1.0f)));
    checkNear(moved.min, Vec3(-std::sqrt(2.0f), -1.0f, -std::sqrt(2.0f)));
    checkNear(moved.max, Vec3(std::sqrt(2.0f), 1.0f, std::sqrt(2.0f)));

    // Any affine transform, shears and flat ones included, against its definition.
    Random random(1);
    for (u32 attempt = 0; attempt < 500; ++attempt)
    {
        CAPTURE(attempt);
        const Aabb source = box(random.point(10.0f), random.point(10.0f));
        Mat4 world(1.0f);
        for (Mat4::length_type column = 0; column < 4; ++column)
        {
            world[column] =
                kay::math::Vec4(random.point(column < 3 ? 2.0f : 10.0f), column < 3 ? 0.0f : 1.0f);
        }
        if (attempt % 10 == 0)
        {
            world[1] = kay::math::Vec4(0.0f); // flattens the box
        }
        Aabb expected;
        for (const Vec3& corner : cornersOf(source))
        {
            expected.expand(Vec3(world * kay::math::Vec4(corner, 1.0f)));
        }
        const Aabb actual = kay::math::transform(world, source);
        checkNear(actual.min, expected.min, 1e-4);
        checkNear(actual.max, expected.max, 1e-4);
    }

    // A matrix that is not made of numbers leaves nothing to hold.
    CHECK(kay::math::transform(Mat4(kNaN), unit).isEmpty());
}

TEST_CASE("math::Plane: the distance is positive on the side of the normal")
{
    const Plane plane{Vec3(0.0f, 0.0f, 1.0f), -2.0f}; // z = 2, seen from farther along Z
    CHECK(plane.distance(Vec3(5.0f, -7.0f, 3.0f)) == 1.0f);
    CHECK(plane.distance(Vec3(5.0f, -7.0f, 2.0f)) == 0.0f);
    CHECK(plane.distance(Vec3(0.0f)) == -2.0f);
}

TEST_CASE("math::Frustum: the planes of a known camera")
{
    // At the origin, looking along -Z, twice as wide as tall.
    const Frustum frustum = Frustum::fromViewProjection(kay::math::perspectiveReverseZ(kFov, 2.0f, kNear));
    const f32 tangentY = std::tan(kFov * 0.5f);
    const f32 tangentX = 2.0f * tangentY;
    // The normals are unit vectors that point inside: the side planes pass through the camera.
    const f32 lengthX = std::sqrt(1.0f + tangentX * tangentX);
    const f32 lengthY = std::sqrt(1.0f + tangentY * tangentY);
    checkNear(frustum.planes[0].normal, Vec3(1.0f, 0.0f, -tangentX) / lengthX);
    checkNear(frustum.planes[1].normal, Vec3(-1.0f, 0.0f, -tangentX) / lengthX);
    checkNear(frustum.planes[2].normal, Vec3(0.0f, 1.0f, -tangentY) / lengthY);
    checkNear(frustum.planes[3].normal, Vec3(0.0f, -1.0f, -tangentY) / lengthY);
    checkNear(frustum.planes[4].normal, Vec3(0.0f, 0.0f, -1.0f));
    for (usize plane = 0; plane < 4; ++plane)
    {
        CHECK(frustum.planes[plane].offset == doctest::Approx(0.0f));
    }
    CHECK(frustum.planes[4].offset == doctest::Approx(-kNear));

    SUBCASE("points")
    {
        CHECK(frustum.contains(Vec3(0.0f, 0.0f, -1.0f)));
        CHECK_FALSE(frustum.contains(Vec3(0.0f, 0.0f, 1.0f)));   // behind
        CHECK_FALSE(frustum.contains(Vec3(0.0f, 0.0f, -0.05f))); // closer than the near plane
        CHECK(frustum.contains(Vec3(0.0f, 0.0f, -0.11f)));
        // On either side of each edge of the image, 10 m away.
        for (const f32 side : {-1.0f, 1.0f})
        {
            CAPTURE(side);
            CHECK(frustum.contains(Vec3(side * 9.99f * tangentX, 0.0f, -10.0f)));
            CHECK_FALSE(frustum.contains(Vec3(side * 10.01f * tangentX, 0.0f, -10.0f)));
            CHECK(frustum.contains(Vec3(0.0f, side * 9.99f * tangentY, -10.0f)));
            CHECK_FALSE(frustum.contains(Vec3(0.0f, side * 10.01f * tangentY, -10.0f)));
        }
        // There is no far plane: what is in front stays in, however far.
        CHECK(frustum.contains(Vec3(0.0f, 0.0f, -1.0e6f)));
        CHECK(frustum.contains(Vec3(1.0e6f * tangentX * 0.99f, 0.0f, -1.0e6f)));
    }
    SUBCASE("spheres")
    {
        // The center is behind the camera: what counts is whether the sphere reaches the near plane.
        CHECK(frustum.intersects(Sphere{Vec3(0.0f, 0.0f, 1.0f), 1.2f}));
        CHECK_FALSE(frustum.intersects(Sphere{Vec3(0.0f, 0.0f, 1.0f), 1.0f}));
        // Beyond the top edge by 1 m, measured across the plane.
        const Vec3 above = Vec3(0.0f, 10.0f * tangentY, -10.0f) - frustum.planes[3].normal;
        CHECK(frustum.intersects(Sphere{above, 1.01f}));
        CHECK_FALSE(frustum.intersects(Sphere{above, 0.99f}));
    }
    SUBCASE("boxes")
    {
        CHECK(frustum.intersects(box(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -5.0f))));
        CHECK_FALSE(frustum.intersects(box(Vec3(-1.0f, -1.0f, 5.0f), Vec3(1.0f, 1.0f, 6.0f))));
        // Around the camera, with no corner in the image.
        CHECK(frustum.intersects(box(Vec3(-100.0f), Vec3(100.0f))));
        // Across the left edge, and just outside of it.
        const f32 left = -10.0f * tangentX;
        CHECK(frustum.intersects(box(Vec3(left - 1.0f, 0.0f, -10.0f), Vec3(left + 0.1f, 1.0f, -10.0f))));
        CHECK_FALSE(
            frustum.intersects(box(Vec3(left - 1.0f, 0.0f, -10.0f), Vec3(left - 0.1f, 1.0f, -10.0f))));
        // A box without a size is a point, an empty one is nowhere.
        CHECK(frustum.intersects(box(Vec3(0.0f, 0.0f, -1.0f), Vec3(0.0f, 0.0f, -1.0f))));
        CHECK_FALSE(frustum.intersects(Aabb{}));
        // A side without an end never hides what may be in view.
        Aabb endless = box(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -5.0f));
        endless.max.y = kInfinity;
        endless.min.y = -kInfinity;
        CHECK(frustum.intersects(endless));
    }
}

TEST_CASE("math::Frustum: the camera of the identity matrix sees from -1 to 1, up to depth 1")
{
    // Not a perspective: the tests of the G-buffer use it, and a directional light will too.
    const Frustum frustum = Frustum::fromViewProjection(Mat4(1.0f));
    CHECK(frustum.contains(Vec3(0.99f, -0.99f, 0.5f)));
    CHECK(frustum.contains(Vec3(0.0f, 0.0f, 1.0f)));
    CHECK_FALSE(frustum.contains(Vec3(1.01f, 0.0f, 0.5f)));
    CHECK_FALSE(frustum.contains(Vec3(0.0f, -1.01f, 0.5f)));
    CHECK_FALSE(frustum.contains(Vec3(0.0f, 0.0f, 1.01f)));
}

TEST_CASE("math::Frustum: random boxes are discarded only when they are outside the image")
{
    Random random(2);
    u32 discarded = 0;
    u32 kept = 0;
    for (u32 attempt = 0; attempt < 20000; ++attempt)
    {
        CAPTURE(attempt);
        // A camera anywhere in a large room, turned anywhere, with any lens and any image.
        const Vec3 eye = random.point(20.0f);
        const Vec3 forward = random.direction();
        const Vec3 up = std::abs(forward.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        const f32 fov = kay::math::radians(random.between(10.0f, 120.0f));
        const Mat4 clipFromWorld =
            kay::math::perspectiveReverseZ(fov, random.between(0.5f, 3.0f), random.between(0.01f, 1.0f)) *
            kay::math::lookAt(eye, eye + forward, up);
        const Vec3 corner = random.point(30.0f);
        const Aabb bounds = box(corner, corner + random.point(5.0f));

        const bool intersects = Frustum::fromViewProjection(clipFromWorld).intersects(bounds);
        (intersects ? kept : discarded) += 1;

        // Behind each plane, the corner that comes closest to passing it, in double precision.
        const glm::dmat4 exact(clipFromWorld);
        std::array<f64, 5> closest{};
        closest.fill(-std::numeric_limits<f64>::infinity());
        for (const Vec3& point : cornersOf(bounds))
        {
            const std::array<f64, 5> distances = clipDistances(exact, point);
            for (usize plane = 0; plane < distances.size(); ++plane)
            {
                closest[plane] = std::max(closest[plane], distances[plane]);
            }
        }
        const f64 margin = *std::min_element(closest.begin(), closest.end());
        // A whole box is outside when all its corners are behind the same plane. Cases closer than 0.1 mm
        // can go either way in single precision.
        if (std::abs(margin) > 1e-4)
        {
            CHECK(intersects == (margin > 0.0));
        }
        // Whatever the planes say, a box with a point in the image is never discarded.
        for (u32 sample = 0; sample < 8 && !intersects; ++sample)
        {
            const Vec3 inside =
                bounds.min + bounds.size() * Vec3(random.between(0.0f, 1.0f), random.between(0.0f, 1.0f),
                                                  random.between(0.0f, 1.0f));
            const std::array<f64, 5> distances = clipDistances(exact, inside);
            CHECK(*std::min_element(distances.begin(), distances.end()) < 1e-4);
        }
    }
    // Most of the boxes around a camera are not in front of it: the test does discard them.
    CHECK(discarded > 12000);
    CHECK(kept > 1000);
}
