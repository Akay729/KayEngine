// SPDX-License-Identifier: MIT
#include "kay/math/Math.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/packing.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "kay/core/Assert.h"

namespace kay::math
{

Mat4 perspectiveReverseZ(f32 fovY, f32 aspect, f32 nearPlane)
{
    KAY_ASSERT_MSG(fovY > 0.0f && fovY < kPi,
                   "perspectiveReverseZ: the field of view must be within (0, pi)");
    KAY_ASSERT_MSG(aspect > 0.0f && nearPlane > 0.0f,
                   "perspectiveReverseZ: aspect and near plane must be positive");
    const f32 focal = 1.0f / std::tan(fovY * 0.5f);
    // Columns: x and y scaled by the focal length; clip z is the near plane's distance and clip w is the
    // distance in front of the camera (-z), so depth = near / distance.
    Mat4 projection(0.0f);
    projection[0][0] = focal / aspect;
    projection[1][1] = focal;
    projection[2][3] = -1.0f;
    projection[3][2] = nearPlane;
    return projection;
}

Mat4 matrixFromColumns(const std::array<f32, 16>& values)
{
    return glm::make_mat4(values.data());
}

Mat3 normalMatrix(const Mat4& transform)
{
    const Mat3 linear(transform);
    if (glm::determinant(linear) == 0.0f)
    {
        return linear;
    }
    return glm::transpose(glm::inverse(linear));
}

Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
{
    // The right-handed variant explicitly, whatever GLM's default handedness.
    return glm::lookAtRH(eye, target, up);
}

f32 halfToFloat(u16 half)
{
    return glm::unpackHalf1x16(half);
}

u16 floatToHalf(f32 value)
{
    return glm::packHalf1x16(value);
}

f32 halton(u32 index, u32 base)
{
    KAY_ASSERT(base >= 2);
    // In double, and kept below 1 at the end: a long run of the largest digit rounds up to 1 in float.
    f64 result = 0.0;
    f64 digitWeight = 1.0;
    while (index > 0)
    {
        digitWeight /= static_cast<f64>(base);
        result += digitWeight * static_cast<f64>(index % base);
        index /= base;
    }
    return std::min(static_cast<f32>(result), std::nextafter(1.0f, 0.0f));
}

} // namespace kay::math
