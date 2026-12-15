// SPDX-License-Identifier: MIT
// The tonemapping of shaders/common/tonemap.slang in C++, in double precision: the reference of the tests of
// the curves and of the pass "Tonemap" (TonemapTests.cpp, ExposureTests.cpp). Written from the published
// definitions, not from the shader: Khronos PBR Neutral as its specification gives it, ACES as in the fit of
// Stephen Hill.
#pragma once

#include <algorithm>
#include <cmath>

#include <glm/common.hpp>
#include <glm/ext/vector_double3.hpp>

#include "kay/math/Math.h"

namespace kay::tests::tonemap
{

using DVec3 = glm::dvec3;

// https://github.com/KhronosGroup/ToneMapping, PBR_Neutral: with x the smallest channel, p the largest one
// after the offset f, k the start of the compression and s the desaturation.
[[nodiscard]] inline DVec3 pbrNeutral(const DVec3& color)
{
    constexpr double kFresnel = 0.04;
    constexpr double kStart = 0.8 - kFresnel;
    constexpr double kDesaturation = 0.15;
    const double x = std::min({color.x, color.y, color.z});
    const double f = x <= 2.0 * kFresnel ? x - x * x / (4.0 * kFresnel) : kFresnel;
    const DVec3 shifted = color - f;
    const double p = std::max({shifted.x, shifted.y, shifted.z});
    if (p <= kStart)
    {
        return shifted;
    }
    const double compressed = 1.0 - (1.0 - kStart) * (1.0 - kStart) / (p + 1.0 - 2.0 * kStart);
    const double g = 1.0 / (kDesaturation * (p - compressed) + 1.0);
    return shifted * (compressed / p) * g + DVec3(compressed) * (1.0 - g);
}

[[nodiscard]] inline DVec3 aces(const DVec3& color)
{
    const DVec3 v(0.59719 * color.x + 0.35458 * color.y + 0.04823 * color.z,
                  0.07600 * color.x + 0.90834 * color.y + 0.01566 * color.z,
                  0.02840 * color.x + 0.13383 * color.y + 0.83777 * color.z);
    const auto fit = [](double x)
    {
        return (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081);
    };
    const DVec3 f(fit(v.x), fit(v.y), fit(v.z));
    const DVec3 result(1.60475 * f.x - 0.53108 * f.y - 0.07367 * f.z,
                       -0.10208 * f.x + 1.10813 * f.y - 0.00605 * f.z,
                       -0.00327 * f.x - 0.07276 * f.y + 1.07602 * f.z);
    return glm::clamp(result, 0.0, 1.0);
}

[[nodiscard]] inline DVec3 none(const DVec3& color)
{
    return glm::clamp(color, 0.0, 1.0);
}

[[nodiscard]] inline double srgbToLinear(double encoded)
{
    return encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4);
}

// What a target of 8 bits in sRGB stores of a linear value, before the rounding to one of its 256 steps: from
// 0 to 255.
[[nodiscard]] inline double srgbSteps(double linear)
{
    const double value = std::clamp(linear, 0.0, 1.0);
    return 255.0 * (value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055);
}

} // namespace kay::tests::tonemap
