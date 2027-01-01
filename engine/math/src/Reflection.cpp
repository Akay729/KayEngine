// SPDX-License-Identifier: MIT
#include "kay/math/Reflection.h"

namespace kay::math
{

KAY_REFLECT(Pose, "math.Pose", 1, KAY_FIELD(position, .description = "Where it is", .unit = "m"),
            KAY_FIELD(rotation, .description = "How it is turned: a quaternion of unit length"),
            KAY_FIELD(scale, .description = "How large it is along each of its axes"))

} // namespace kay::math
