// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderSettings.h"

namespace kay::rhi
{
struct FrameTimings;
}

namespace kay::render
{

// Chooses the size of the 3D image from how long the GPU takes, so that every frame stays within the time of
// DynamicResolutionSettings::targetFrameRate. Renderer has one and gives it the times of every frame; it has
// no device of its own, so a test can give it made-up times.
//
// It looks at the median of the last kWindow frames, which a single slow frame does not move. Above the
// target it goes down, as many steps as the time asks for if it follows the number of pixels. Below, it goes
// up by one step, and only if the frame would stay within kHeadroom of the target even if all of its time
// followed the number of pixels: part of it does not, so what comes after is never above the target, and the
// scale does not swing between two values. After a change it waits for the frames drawn at the old scale to
// go by.
class DynamicResolution
{
public:
    // The frames whose median it looks at.
    static constexpr u32 kWindow = 8;
    // The frames after a change whose times are still those of the scale before.
    static constexpr u32 kLatency = 4;
    // How many windows in a row must have room before it goes up.
    static constexpr u32 kCalmWindows = 3;
    // The scale changes by multiples of this.
    static constexpr f32 kStep = 0.05f;
    // The part of the target that it aims at.
    static constexpr f64 kHeadroom = 0.9;

    // Takes in the times of a finished frame (rhi::Device::frameTimings), once each: the same frame again
    // changes nothing, nor does one that the GPU could not time. `largest` is the highest scale: the one of
    // RenderSettings::resolutionScale.
    void update(const DynamicResolutionSettings& settings, f32 largest, const rhi::FrameTimings& timings);
    // Goes back to the highest scale: while the settings turn it off.
    void reset();
    // How large the next image is, as a fraction of each side of the output: `largest` at most.
    [[nodiscard]] f32 scale() const { return m_scale; }

private:
    void setScale(f32 scale);

    f32 m_scale = 1.0f;
    std::array<f64, kWindow> m_times{}; // milliseconds
    u32 m_count = 0;
    u32 m_skip = 0; // frames still to ignore
    u32 m_calmWindows = 0;
    u64 m_lastFrame = 0;
};

// The size of an image that is `scale` times as large as `output` on each side, with an even number of
// pixels: at half resolution the ambient occlusion takes blocks of 2 x 2 of them. Never more than `largest`,
// and `largest` itself from there on.
[[nodiscard]] platform::Extent2D dynamicExtent(platform::Extent2D output, f32 scale,
                                               platform::Extent2D largest);

} // namespace kay::render
