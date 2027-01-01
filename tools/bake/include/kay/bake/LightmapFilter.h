// SPDX-License-Identifier: MIT
#pragma once

// What the network of the Denoiser cannot do alone. It sees a page, where a door is made of many narrow
// charts, each too small to tell the noise from the light; here the texels are compared with those that are
// near them on the surfaces of the level, of whatever chart.

#include <memory>
#include <span>

#include "kay/bake/LightmapGBuffer.h"
#include "kay/bake/LightmapImage.h"
#include "kay/core/Types.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::bake
{

// The texels of a page, by where they are in the world. In the order of the functions:
//
//     filter.spreadFireflies(image);
//     denoiser.denoise(image);
//     filter.smooth(image);
//     addDirectLight(image, texels, light);
//     filter.lightDarkCharts(image);
//     fillLightmap(image);
//
// Two texels are neighbors when they lie on the same plane, or nearly, and face the same way: the light of a
// wall does not go to its other side, nor to the floor.
class LightmapFilter
{
public:
    // `texels` are those of the page, which is `size` large, and `texelSize` the side of most of them, in
    // meters: how far each function looks is a number of texels. All the threads of `jobs` work, called from
    // one of them; the result is the same with any number of threads, and without (nullptr).
    LightmapFilter(const LightmapSize& size, std::span<const LightmapTexel> texels, f32 texelSize,
                   JobSystem* jobs);
    ~LightmapFilter();
    LightmapFilter(LightmapFilter&& other) noexcept;
    LightmapFilter& operator=(LightmapFilter&& other) noexcept;
    LightmapFilter(const LightmapFilter&) = delete;
    LightmapFilter& operator=(const LightmapFilter&) = delete;

    // `image` is that of the same texels (buildLightmapImage).

    // Before the network. One path in a million meets a surface right beside a lamp, and its texel is ten
    // times as bright as those around it: what it has more than them goes to them, in equal parts. No light
    // is lost: the network would take it away instead, or leave a spot.
    void spreadFireflies(LightmapImage& image) const;

    // After the network: each texel becomes the average of its neighbors, the more the light of each is like
    // its own. What changes sharply stays: the foot of a piece of furniture, the two sides of a shelf.
    void smooth(LightmapImage& image) const;

    // The charts where nobody is Lit, as the sides of a board that stands a hair away from the next one:
    // their texels take the light of those of the same object that are Lit and near them, and are Lit. In the
    // other charts fillLightmap does it.
    void lightDarkCharts(LightmapImage& image) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake
