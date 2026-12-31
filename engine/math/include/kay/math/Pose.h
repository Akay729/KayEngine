// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::math
{

// Where something is, how it is turned and how large: what moves is described this way rather than with a
// matrix, because between two poses there is a way that a rigid object can go along (interpolate), while the
// average of two matrices bends it.
struct Pose
{
    Vec3 position{0.0f};
    Quat rotation = glm::identity<Quat>(); // of unit length
    Vec3 scale{1.0f};                      // along the axes of the object, before it is turned

    // Scaled, then turned, then moved.
    [[nodiscard]] Mat4 matrix() const;
    bool operator==(const Pose&) const = default;
};

// The pose that `matrix` gives. A mirrored one (determinant below 0) gets a negative scale along x. A pose
// cannot hold a shear, which comes from turning inside a parent of non-uniform scale: only the rest of the
// matrix is kept. One that flattens space onto a line or a point has no rotation to find: the identity.
[[nodiscard]] Pose poseFromMatrix(const Mat4& matrix);

// The pose at `alpha` of the way between two, 0 giving `from` and 1 `to`: position and scale go straight,
// the rotation turns at a constant rate along the shorter arc.
[[nodiscard]] Pose interpolate(const Pose& from, const Pose& to, f32 alpha);

} // namespace kay::math
