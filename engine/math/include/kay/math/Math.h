// SPDX-License-Identifier: MIT
#pragma once

// Vectors, matrices and quaternions: GLM with the project's conventions (ARCHITECTURE.md §4). Right-handed,
// Y up, 1 unit = 1 meter; matrices are column-major, laid out in memory like the shaders' (which write
// mul(M, v)); reversed Z with the far plane at infinity. GLM's configuration macros are set on the target
// (cmake/KayDependencies.cmake): depth from 0 to 1 and no implicit conversions between vector types. GLM's
// own functions (glm::dot, glm::normalize, glm::translate, ...) work on these types directly.

#include <array>

#include <glm/ext/matrix_float3x3.hpp>
#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/ext/vector_float4.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include "kay/core/Types.h"

namespace kay::math
{

using Vec2 = glm::vec2;
using Vec3 = glm::vec3;
using Vec4 = glm::vec4;
using Mat3 = glm::mat3;
using Mat4 = glm::mat4;
using Quat = glm::quat;

// Tightly packed, like the scalar layout of the shaders' buffers and push constants: a C++ struct of these
// types can mirror a shader struct byte for byte.
static_assert(sizeof(Vec3) == 12 && sizeof(Vec4) == 16 && sizeof(Mat3) == 36 && sizeof(Mat4) == 64,
              "GLM types must not be padded");

inline constexpr f32 kPi = 3.14159265358979323846f;

[[nodiscard]] constexpr f32 radians(f32 degrees)
{
    return degrees * (kPi / 180.0f);
}

[[nodiscard]] constexpr f32 degrees(f32 radians)
{
    return radians * (180.0f / kPi);
}

// Perspective projection with reversed Z and the far plane at infinity: a point on the near plane gets depth
// 1, depth tends to 0 far away, and a point behind the camera gets a negative w. `fovY` is the vertical field
// of view in radians, `aspect` is width / height, `nearPlane` is in meters. No Y flip: the viewport's
// negative height takes care of it (rhi::CommandList::beginRendering).
[[nodiscard]] Mat4 perspectiveReverseZ(f32 fovY, f32 aspect, f32 nearPlane);

// The matrix whose 16 values are listed column by column, as glTF and assets::SceneAsset store it.
[[nodiscard]] Mat4 matrixFromColumns(const std::array<f32, 16>& values);

// The matrix that carries normals through `transform`: the inverse transpose of its upper-left 3x3, which
// keeps them perpendicular to the surface under a non-uniform scale. The results are not unit length:
// normalize them. A transform that flattens space (determinant 0) has no inverse: its own 3x3 is returned
// instead.
[[nodiscard]] Mat3 normalMatrix(const Mat4& transform);

// View matrix of a camera at `eye` looking at `target`: the camera looks along its -Z, with its +Y towards
// `up`. `up` must not be parallel to the view direction.
[[nodiscard]] Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up);

// The value of an IEEE 754 half-precision float, as RGBA16_SFLOAT textures store it: exact, infinities and
// NaN included.
[[nodiscard]] f32 halfToFloat(u16 half);
// The half-precision float nearest to `value`: infinity from 65520 on.
[[nodiscard]] u16 floatToHalf(f32 value);

// The `index`-th number of the Halton sequence in `base` (2, 3, 5, ...), in [0, 1): `index` written in `base`
// with its digits mirrored after the point. halton(1, 2) is 1/2, halton(2, 2) 1/4, halton(3, 2) 3/4. Points
// of two sequences in different prime bases cover a square evenly, however many are taken; index 0 gives 0.
[[nodiscard]] f32 halton(u32 index, u32 base);

} // namespace kay::math
