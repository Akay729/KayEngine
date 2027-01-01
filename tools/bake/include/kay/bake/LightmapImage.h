// SPDX-License-Identifier: MIT
#pragma once

// A page of the lightmaps as an image: the light of its texels, and that of the texels around them, which the
// filter of the GPU reads too.

#include <span>
#include <vector>

#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/bake/PathTracer.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::bake
{

// The part of a linear color that the eye takes for its brightness, as in the shaders.
[[nodiscard]] f32 luminance(const math::Vec3& color);

// What the light of a texel is worth.
enum class TexelState : u8
{
    Free,   // no surface touches it
    Hidden, // a surface does, inside something else or in a gap: nobody can see it, its light means nothing
    Dark,   // a surface does, and no light comes there
    Lit,    // it has a light, which can be 0 by chance: see buildLightmapImage
};

// The size of a page, and for each of its texels, row by row, what TexelLight says of it.
struct LightmapImage
{
    u32 width = 0;
    u32 height = 0;
    std::vector<math::Vec3> light;     // linear color, in lux
    std::vector<math::Vec3> direction; // where it comes from: the more the directions, the shorter
    std::vector<TexelState> states;

    [[nodiscard]] usize indexOf(const LightmapTexel& texel) const { return usize{texel.y} * width + texel.x; }
};

// The charts of a page: the pieces of surface made of the texels that are not Free and touch, by a side or by
// a corner.
struct LightmapCharts
{
    static constexpr u32 kNone = ~0u;

    std::vector<u32>
        texels; // for each texel of the page, row by row, its chart; kNone for those that are Free
    u32 count = 0;
};
[[nodiscard]] LightmapCharts findCharts(const LightmapImage& image);

// A texel with TexelLight::insideFraction over this is Hidden.
inline constexpr f32 kHiddenFraction = 0.5f;

// How far from the texels with a surface fillLightmap goes, in texels: as far as the filter of the GPU and
// the blocks of the compressed formats.
inline constexpr u32 kLightmapFillReach = kLightmapBlockSide;

// The light that is not straight from the lamps (TexelLight::indirect) of a page `size` large. `texels` are
// those of the page (LightmapGBuffer::pages), and `light` has one for each. The texels that are not Lit are
// black: see fillLightmap.
//
// A texel without light is Dark where those around it have found one with many paths, or with none: there, no
// light comes. Where they have found it with few, as that of a small panel, this one has missed it by chance:
// it is Lit, with a light of 0. Others have found more than their part, and only with all of them is the
// average right.
[[nodiscard]] LightmapImage buildLightmapImage(const LightmapSize& size,
                                               std::span<const LightmapTexel> texels,
                                               std::span<const TexelLight> light);

// Adds the light straight from the lamps (TexelLight::direct) to the texels that are Lit, which then have a
// single direction for both. After the denoiser: it has no noise, and its shadows would only be blurred.
void addDirectLight(LightmapImage& image, std::span<const LightmapTexel> texels,
                    std::span<const TexelLight> light);

// Gives a light to the texels that have none of their own, whatever they had before: that of the nearest ones
// that are Lit. Those that are Hidden take it from their chart, however far, so that a wall stays clear up to
// the foot of what stands against it. Those that are Dark, from within kLightmapFillReach texels: the filter
// of the GPU must not bring their black out of a gap, but the floor of a room without lamps stays black, also
// when that of the room beside it is the same surface. Those that are Free take it last, from as far. The
// others, and the charts where nobody is Lit, are black.
void fillLightmap(LightmapImage& image);

} // namespace kay::bake
