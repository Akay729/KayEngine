// SPDX-License-Identifier: MIT
#include "kay/math/Pose.h"

namespace kay::math
{

Mat4 Pose::matrix() const
{
    // In the order of cgltf, the reader of the glTF files, and not of glm::mat3_cast: a node that goes from a
    // glTF file into a level gives the same matrix, to the last bit.
    const Quat& q = rotation;
    const Vec3 x(1.0f - 2.0f * q.y * q.y - 2.0f * q.z * q.z, 2.0f * q.x * q.y + 2.0f * q.z * q.w,
                 2.0f * q.x * q.z - 2.0f * q.y * q.w);
    const Vec3 y(2.0f * q.x * q.y - 2.0f * q.z * q.w, 1.0f - 2.0f * q.x * q.x - 2.0f * q.z * q.z,
                 2.0f * q.y * q.z + 2.0f * q.x * q.w);
    const Vec3 z(2.0f * q.x * q.z + 2.0f * q.y * q.w, 2.0f * q.y * q.z - 2.0f * q.x * q.w,
                 1.0f - 2.0f * q.x * q.x - 2.0f * q.y * q.y);
    return {Vec4(x * scale.x, 0.0f), Vec4(y * scale.y, 0.0f), Vec4(z * scale.z, 0.0f), Vec4(position, 1.0f)};
}

Pose poseFromMatrix(const Mat4& matrix)
{
    Mat3 axes(matrix);
    Pose pose;
    pose.position = Vec3(matrix[3]);
    pose.scale = Vec3(glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]));
    if (glm::determinant(axes) < 0.0f)
    {
        pose.scale.x = -pose.scale.x;
    }
    int flat = 0;
    for (int i = 0; i < 3; ++i)
    {
        if (pose.scale[i] != 0.0f)
        {
            axes[i] /= pose.scale[i];
        }
        else
        {
            ++flat;
        }
    }
    if (flat > 1)
    {
        return pose;
    }
    // The other two axes tell where a flat one points.
    for (int i = 0; i < 3 && flat == 1; ++i)
    {
        if (pose.scale[i] == 0.0f)
        {
            axes[i] = glm::cross(axes[(i + 1) % 3], axes[(i + 2) % 3]);
        }
    }
    pose.rotation = glm::normalize(glm::quat_cast(axes));
    return pose;
}

Pose interpolate(const Pose& from, const Pose& to, f32 alpha)
{
    // from + (to - from) * alpha, and not the weighted sum of the two, which is not exact for what is still.
    Pose pose;
    pose.position = from.position + (to.position - from.position) * alpha;
    pose.scale = from.scale + (to.scale - from.scale) * alpha;
    pose.rotation = glm::slerp(from.rotation, to.rotation, alpha);
    return pose;
}

} // namespace kay::math
