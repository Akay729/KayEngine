// SPDX-License-Identifier: MIT
#include "kay/render/DynamicResolution.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "kay/rhi/Device.h"

namespace kay::render
{

void DynamicResolution::setScale(f32 scale)
{
    m_scale = scale;
    m_count = 0;
    m_calmWindows = 0;
    m_skip = kLatency;
}

void DynamicResolution::reset()
{
    *this = DynamicResolution{};
}

void DynamicResolution::update(const DynamicResolutionSettings& settings, f32 largest,
                               const rhi::FrameTimings& timings)
{
    const f32 smallest =
        std::min(std::clamp(settings.minScale, DynamicResolutionSettings::kMinScale, 1.0f), largest);
    if (m_scale < smallest || m_scale > largest)
    {
        setScale(std::clamp(m_scale, smallest, largest)); // the settings have changed
    }
    if (settings.forcedScale > 0.0f)
    {
        setScale(std::clamp(settings.forcedScale, smallest, largest));
        return;
    }
    if (!timings.gpuTimesAvailable || timings.frameNumber == m_lastFrame)
    {
        return;
    }
    m_lastFrame = timings.frameNumber;
    if (m_skip > 0)
    {
        --m_skip;
        return;
    }
    m_times[m_count++] = timings.gpuMilliseconds;
    if (m_count < kWindow)
    {
        return;
    }
    m_count = 0;
    std::ranges::nth_element(m_times, m_times.begin() + kWindow / 2);
    const f64 time = m_times[kWindow / 2];
    const f64 target = 1000.0 / static_cast<f64>(std::clamp(settings.targetFrameRate,
                                                            DynamicResolutionSettings::kMinFrameRate,
                                                            DynamicResolutionSettings::kMaxFrameRate));
    const auto stepBelow = [](f64 scale)
    {
        return static_cast<f32>(std::floor(scale / static_cast<f64>(kStep) + 1e-3)) * kStep;
    };
    if (time > target)
    {
        m_calmWindows = 0;
        // As if all the time followed the number of pixels; what does not takes another round.
        const f64 wanted = static_cast<f64>(m_scale) * std::sqrt(kHeadroom * target / time);
        const f32 next = std::max(std::min(stepBelow(wanted), m_scale - kStep), smallest);
        if (next < m_scale)
        {
            setScale(next);
        }
        return;
    }
    const f32 next = std::min(stepBelow(static_cast<f64>(m_scale)) + kStep, largest);
    const f64 growth = static_cast<f64>(next) / static_cast<f64>(m_scale);
    if (next <= m_scale || time * growth * growth > kHeadroom * target)
    {
        m_calmWindows = 0;
        return;
    }
    if (++m_calmWindows == kCalmWindows)
    {
        setScale(next);
    }
}

platform::Extent2D dynamicExtent(platform::Extent2D output, f32 scale, platform::Extent2D largest)
{
    const auto side = [scale](u32 pixels, u32 most)
    {
        const auto even = 2 * static_cast<u32>(std::lround(static_cast<f32>(pixels) * scale * 0.5f));
        return std::clamp(even, std::min(2u, most), most);
    };
    const platform::Extent2D size = {side(output.width, largest.width), side(output.height, largest.height)};
    // Almost the largest: a size of one pixel less would be resampled for nothing.
    return size.width + 2 > largest.width && size.height + 2 > largest.height ? largest : size;
}

} // namespace kay::render
