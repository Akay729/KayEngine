// SPDX-License-Identifier: MIT
#pragma once

// Real spherical harmonics up to degree 2: a color for every direction, in nine coefficients. Few, and enough
// for the light that a matte surface gets from everywhere around it: whichever way it faces, the error is
// about 1% for the light of a room (Ramamoorthi and Hanrahan, "An Efficient Representation for Irradiance
// Environment Maps", 2001).

#include <array>

#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::math
{

inline constexpr usize kHarmonicCount = 9;

// Each coefficient is a linear color. The order is by degree, then by y, z, x; yx, yz, 3z²-1, zx, x²-y².
struct SphericalHarmonics
{
    std::array<Vec3, kHarmonicCount> coefficients{Vec3(0.0f), Vec3(0.0f), Vec3(0.0f), Vec3(0.0f), Vec3(0.0f),
                                                  Vec3(0.0f), Vec3(0.0f), Vec3(0.0f), Vec3(0.0f)};

    SphericalHarmonics& operator+=(const SphericalHarmonics& other);
    SphericalHarmonics& operator*=(f32 factor);
    [[nodiscard]] bool operator==(const SphericalHarmonics& other) const = default;
};

// The nine functions in a direction, a unit vector.
[[nodiscard]] std::array<f32, kHarmonicCount> harmonicsAt(const Vec3& direction);

// The color that `harmonics` has in a direction, a unit vector. It can be a little below 0 where the function
// it stands for is nearly black beside something bright.
[[nodiscard]] Vec3 valueAt(const SphericalHarmonics& harmonics, const Vec3& direction);

// Adds a light that comes from `direction`, a unit vector: its luminance times the solid angle it fills, or
// the illuminance of a surface that faces a lamp.
void addLight(SphericalHarmonics& light, const Vec3& direction, const Vec3& color);

// From the light that comes from each direction to the illuminance of a surface that faces each direction:
// the light of the half of the sphere in front of it, by its cosine.
[[nodiscard]] SphericalHarmonics illuminanceFrom(const SphericalHarmonics& light);

} // namespace kay::math
