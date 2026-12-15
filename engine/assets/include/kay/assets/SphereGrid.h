// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Assert.h"
#include "kay/core/Types.h"

namespace kay::assets
{

// The sphere grid: the engine's check of its materials and of its lights, by eye (kay-sandbox --scene
// spheres) and by tests/render/SphereGridTests.cpp, which compares it with the BRDF computed on the CPU.
//
// kSphereGridSide rows of as many spheres, all of one base color, in the plane z = 0 around the origin, to be
// seen from +Z: from left to right (+X) they get rougher, from the lowest row to the highest (+Y) more
// metallic.
inline constexpr u32 kSphereGridSide = 7;
inline constexpr f32 kSphereGridRadius = 0.1f;   // of a sphere, in meters
inline constexpr f32 kSphereGridSpacing = 0.25f; // between the centers of two neighbors, in meters
// An orange, linear RGB: saturated, so that the reflections of the metals, which take it, differ from the
// white ones of the dielectrics. In sRGB it is (240, 140, 40).
inline constexpr std::array<f32, 3> kSphereGridBaseColor = {0.871367f, 0.262251f, 0.021219f};

// The roughness of the spheres of a column, 0 for the leftmost: from 0.2 to 1. Like the metallic factors,
// they are multiples of 1/255, which the G-buffer stores exactly.
[[nodiscard]] constexpr f32 sphereGridRoughness(u32 column)
{
    KAY_ASSERT(column < kSphereGridSide);
    return static_cast<f32>(51 + 34 * column) / 255.0f;
}

// The metallic factor of the spheres of a row, 0 for the lowest: from 0, a dielectric, to 1, a metal.
[[nodiscard]] constexpr f32 sphereGridMetallic(u32 row)
{
    KAY_ASSERT(row < kSphereGridSide);
    return static_cast<f32>((255 * row + 3) / 6) / 255.0f;
}

// The grid as a scene asset, as if it came from a glTF file. Node, mesh and material row * kSphereGridSide +
// column are those of one sphere. Two more nodes place the lights: "Front light", a directional light that
// shines along -Z, from behind whoever looks at the grid, and "Side light", a point light on the right.
[[nodiscard]] SceneAsset makeSphereGrid();

} // namespace kay::assets
