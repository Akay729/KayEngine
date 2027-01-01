// SPDX-License-Identifier: MIT
#include "kay/math/SphericalHarmonics.h"

namespace kay::math
{

SphericalHarmonics& SphericalHarmonics::operator+=(const SphericalHarmonics& other)
{
    for (usize i = 0; i < kHarmonicCount; ++i)
    {
        coefficients[i] += other.coefficients[i];
    }
    return *this;
}

SphericalHarmonics& SphericalHarmonics::operator*=(f32 factor)
{
    for (Vec3& coefficient : coefficients)
    {
        coefficient *= factor;
    }
    return *this;
}

std::array<f32, kHarmonicCount> harmonicsAt(const Vec3& direction)
{
    // sqrt(1 / 4pi), sqrt(3 / 4pi), sqrt(15 / 4pi), sqrt(5 / 16pi), sqrt(15 / 16pi). The same numbers are in
    // tools/bake/shaders/path_tracer.slang and in shaders/common/probes.slang.
    const auto& [x, y, z] = std::array{direction.x, direction.y, direction.z};
    return {0.282095f,
            0.488603f * y,
            0.488603f * z,
            0.488603f * x,
            1.092548f * x * y,
            1.092548f * y * z,
            0.315392f * (3.0f * z * z - 1.0f),
            1.092548f * z * x,
            0.546274f * (x * x - y * y)};
}

Vec3 valueAt(const SphericalHarmonics& harmonics, const Vec3& direction)
{
    const std::array<f32, kHarmonicCount> functions = harmonicsAt(direction);
    Vec3 value(0.0f);
    for (usize i = 0; i < kHarmonicCount; ++i)
    {
        value += harmonics.coefficients[i] * functions[i];
    }
    return value;
}

void addLight(SphericalHarmonics& light, const Vec3& direction, const Vec3& color)
{
    const std::array<f32, kHarmonicCount> functions = harmonicsAt(direction);
    for (usize i = 0; i < kHarmonicCount; ++i)
    {
        light.coefficients[i] += color * functions[i];
    }
}

SphericalHarmonics illuminanceFrom(const SphericalHarmonics& light)
{
    // What the cosine leaves of each degree.
    constexpr std::array<f32, 3> kCosine = {kPi, kPi * 2.0f / 3.0f, kPi / 4.0f};
    SphericalHarmonics illuminance = light;
    for (usize i = 0; i < kHarmonicCount; ++i)
    {
        illuminance.coefficients[i] *= kCosine[i == 0 ? 0 : (i < 4 ? 1 : 2)];
    }
    return illuminance;
}

} // namespace kay::math
