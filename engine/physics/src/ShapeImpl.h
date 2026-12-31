// SPDX-License-Identifier: MIT
#pragma once

#include "Jolt.h"
#include "kay/physics/CollisionShape.h"

namespace kay::physics
{

struct CollisionShape::Impl
{
    JPH::RefConst<JPH::Shape> shape;
};

} // namespace kay::physics
