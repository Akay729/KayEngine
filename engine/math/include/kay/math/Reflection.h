// SPDX-License-Identifier: MIT
// The vectors and the quaternion of kay::math as types of the fields that kay/core/Reflection.h describes.
// Include it where a description has one of them.
#pragma once

#include <cstddef>

#include "kay/core/Reflection.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"

// In kay, where TypeTag is: the types are GLM's.
namespace kay
{

[[nodiscard]] inline const TypeInfo& describeType(TypeTag<math::Vec2>)
{
    return detail::kPlainType<math::Vec2, TypeKind::Vector, 2>;
}
[[nodiscard]] inline const TypeInfo& describeType(TypeTag<math::Vec3>)
{
    return detail::kPlainType<math::Vec3, TypeKind::Vector, 3>;
}
[[nodiscard]] inline const TypeInfo& describeType(TypeTag<math::Vec4>)
{
    return detail::kPlainType<math::Vec4, TypeKind::Vector, 4>;
}

// TypeKind::Quaternion has x first.
static_assert(sizeof(math::Quat) == 16 && offsetof(math::Quat, x) == 0 && offsetof(math::Quat, w) == 12);
[[nodiscard]] inline const TypeInfo& describeType(TypeTag<math::Quat>)
{
    return detail::kPlainType<math::Quat, TypeKind::Quaternion>;
}

} // namespace kay

namespace kay::math
{

KAY_DESCRIBED(Pose);

} // namespace kay::math
