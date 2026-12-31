// SPDX-License-Identifier: MIT
#pragma once

#include "Jolt.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/Surface.h"

namespace kay::physics
{

struct CollisionShape::Impl
{
    JPH::RefConst<JPH::Shape> shape;
};

// What the triangle, or the solid, that `part` names in `shape` is made of.
[[nodiscard]] SurfaceId surfaceOf(const JPH::Shape& shape, const JPH::SubShapeID& part);

} // namespace kay::physics
