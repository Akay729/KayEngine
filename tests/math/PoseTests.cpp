// SPDX-License-Identifier: MIT
// Position, rotation and scale: to and from a matrix, and the way between two poses.
#include <algorithm>
#include <cmath>
#include <initializer_list>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"

namespace
{

using kay::f32;
using kay::math::interpolate;
using kay::math::Mat4;
using kay::math::Pose;
using kay::math::poseFromMatrix;
using kay::math::Quat;
using kay::math::radians;
using kay::math::Vec3;

// The largest difference between two matrices, value by value.
[[nodiscard]] f32 difference(const Mat4& a, const Mat4& b)
{
    f32 largest = 0.0f;
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            largest = std::max(largest, std::abs(a[column][row] - b[column][row]));
        }
    }
    return largest;
}

[[nodiscard]] Pose makePose(const Vec3& position, f32 degrees, const Vec3& axis, const Vec3& scale)
{
    Pose pose;
    pose.position = position;
    pose.rotation = glm::angleAxis(radians(degrees), glm::normalize(axis));
    pose.scale = scale;
    return pose;
}

} // namespace

TEST_CASE("math::Pose: its matrix scales, then turns, then moves")
{
    CHECK(Pose{}.matrix() == Mat4(1.0f));
    const Pose pose = makePose({1.0f, 2.0f, 3.0f}, 50.0f, {1.0f, 2.0f, -1.0f}, {2.0f, 0.5f, 3.0f});
    const Mat4 expected = glm::translate(Mat4(1.0f), pose.position) *
                          glm::rotate(Mat4(1.0f), radians(50.0f), Vec3(1.0f, 2.0f, -1.0f)) *
                          glm::scale(Mat4(1.0f), pose.scale);
    CHECK(difference(pose.matrix(), expected) < 1e-5f);
}

TEST_CASE("math::poseFromMatrix: finds the pose that gives the matrix")
{
    CHECK((poseFromMatrix(Mat4(1.0f)) == Pose{}));
    const Vec3 position(-4.0f, 0.5f, 7.0f);
    const Vec3 axis(0.3f, -1.0f, 0.6f);
    // Every rotation, those around half a turn included; stretched, mirrored, and flat along each axis.
    for (const Vec3& scale : {Vec3(1.0f), Vec3(2.0f, 0.5f, 3.0f), Vec3(1.0f, -2.0f, 1.0f), Vec3(-1.5f),
                              Vec3(0.0f, 1.0f, 2.0f), Vec3(1.0f, 0.0f, 2.0f), Vec3(1.0f, 2.0f, 0.0f)})
    {
        for (f32 degrees = 0.0f; degrees < 360.0f; degrees += 15.0f)
        {
            CAPTURE(degrees);
            CAPTURE(scale.x);
            CAPTURE(scale.y);
            CAPTURE(scale.z);
            const Mat4 matrix = makePose(position, degrees, axis, scale).matrix();
            const Pose found = poseFromMatrix(matrix);
            CHECK(glm::length(found.rotation) == doctest::Approx(1.0f));
            CHECK(difference(found.matrix(), matrix) < 1e-5f);
        }
    }
    // Only a line or a point is left: no rotation, and no number that is not one.
    const Pose line = poseFromMatrix(makePose(position, 40.0f, axis, {0.0f, 0.0f, 2.0f}).matrix());
    CHECK(line.position == position);
    CHECK((line.rotation == Pose{}.rotation));
    CHECK(line.scale.z == doctest::Approx(2.0f));
    CHECK((poseFromMatrix(Mat4(0.0f)).rotation == Pose{}.rotation));
}

TEST_CASE("math::interpolate: straight for the position and the scale, at a constant rate for the rotation")
{
    const Vec3 up(0.0f, 1.0f, 0.0f);
    const Pose from = makePose({1.0f, 0.0f, 0.0f}, 10.0f, up, Vec3(1.0f));
    const Pose to = makePose({3.0f, -4.0f, 0.0f}, 100.0f, up, {2.0f, 1.0f, 1.0f});
    const Pose quarter = interpolate(from, to, 0.25f);
    CHECK(glm::distance(quarter.position, Vec3(1.5f, -1.0f, 0.0f)) < 1e-6f);
    CHECK(glm::distance(quarter.scale, Vec3(1.25f, 1.0f, 1.0f)) < 1e-6f);
    for (const f32 alpha : {0.0f, 0.1f, 0.25f, 0.5f, 0.9f, 1.0f})
    {
        CAPTURE(alpha);
        const Quat rotation = interpolate(from, to, alpha).rotation;
        CHECK(glm::length(rotation) == doctest::Approx(1.0f));
        // Every tenth of the way is a tenth of the 90 degrees: the weighted sum of the two would be ahead or
        // behind.
        CHECK(kay::math::degrees(glm::angle(rotation)) == doctest::Approx(10.0f + 90.0f * alpha));
    }

    // The same orientation has two quaternions: the way stays the shorter one.
    Pose other = to;
    other.rotation = -to.rotation;
    CHECK(difference(interpolate(from, other, 0.5f).matrix(), interpolate(from, to, 0.5f).matrix()) < 1e-5f);

    // What is still stays exactly where it is.
    const Pose still = interpolate(to, to, 0.3f);
    CHECK(still.position == to.position);
    CHECK(still.scale == to.scale);
}
