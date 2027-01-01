// SPDX-License-Identifier: MIT
#pragma once

// The faces of a cubemap as Vulkan reads them: 0 to 5 are +X, -X, +Y, -Y, +Z and -Z.

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::math
{

inline constexpr u32 kCubeFaceCount = 6;

// Where a face looks, and where its image goes: unit vectors along the axes. Seen from the center, the image
// of a face is the mirror of what a camera that looks there would show: its right is the camera's left
// (Vulkan 1.3, "Cube Map Face Selection").
struct CubeFace
{
    Vec3 forward{0.0f};
    Vec3 right{0.0f}; // from the left of the image to its right
    Vec3 down{0.0f};  // from its top to its bottom
};
[[nodiscard]] CubeFace cubeFace(u32 face);

// The unit vector toward what the point (`u`, `v`) of a face shows: from 0 to 1, from the left and from the
// top of the image.
[[nodiscard]] Vec3 cubeDirection(u32 face, f32 u, f32 v);

// The part of the sphere, in steradians, that the texel (`x`, `y`) of a face with `side` texels on a side
// fills. Those of the six faces add up to 4 pi.
[[nodiscard]] f32 cubeTexelSolidAngle(u32 x, u32 y, u32 side);

} // namespace kay::math
