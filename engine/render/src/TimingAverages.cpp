// SPDX-License-Identifier: MIT
#include "kay/render/TimingAverages.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "kay/rhi/Device.h"

namespace kay::render
{

void TimingAverages::addFrameTimings(const rhi::FrameTimings& timings)
{
    if (timings.frameNumber == 0 || timings.frameNumber == m_lastFrame)
    {
        return;
    }
    m_lastFrame = timings.frameNumber;
    ++m_timedFrames;
    m_cpuMilliseconds += timings.cpuMilliseconds;
    if (timings.latencyAvailable)
    {
        ++m_shownFrames;
        m_latencyMilliseconds += timings.latencyMilliseconds;
    }
    if (!timings.gpuTimesAvailable)
    {
        return;
    }
    ++m_gpuFrames;
    m_gpuMilliseconds += timings.gpuMilliseconds;
    u32 previous = kNoPass;
    for (const rhi::GpuTimerResult& timer : timings.timers)
    {
        const u32 index = passIndex(timer.name, timer.depth, previous);
        PassSums& pass = m_passes[index];
        pass.gpuMilliseconds += timer.milliseconds;
        if (pass.lastGpuFrame != timings.frameNumber)
        {
            pass.lastGpuFrame = timings.frameNumber;
            ++pass.gpuFrames;
        }
        previous = index;
    }
}

void TimingAverages::addPassCpuTimes(std::span<const PassCpuTime> passes)
{
    ++m_cpuFrameCount;
    u32 previous = kNoPass;
    for (const PassCpuTime& time : passes)
    {
        const u32 index = passIndex(time.name, 0, previous);
        PassSums& pass = m_passes[index];
        pass.cpuMilliseconds += time.milliseconds;
        if (pass.lastCpuFrame != m_cpuFrameCount)
        {
            pass.lastCpuFrame = m_cpuFrameCount;
            ++pass.cpuFrames;
        }
        previous = index;
    }
}

void TimingAverages::addDrawnFrame()
{
    ++m_drawnFrames;
}

FrameFigures TimingAverages::takeAverages(f64 seconds)
{
    FrameFigures figures;
    figures.framesPerSecond = seconds > 0.0 ? static_cast<f64>(m_drawnFrames) / seconds : 0.0;
    figures.timedFrames = m_timedFrames;
    if (m_timedFrames > 0)
    {
        figures.cpuMilliseconds = m_cpuMilliseconds / static_cast<f64>(m_timedFrames);
    }
    if (m_gpuFrames > 0)
    {
        figures.hasGpuTime = true;
        figures.gpuMilliseconds = m_gpuMilliseconds / static_cast<f64>(m_gpuFrames);
    }
    if (m_shownFrames > 0)
    {
        figures.hasLatency = true;
        figures.latencyMilliseconds = m_latencyMilliseconds / static_cast<f64>(m_shownFrames);
    }
    const f64 slowest = std::max(figures.cpuMilliseconds, figures.gpuMilliseconds);
    figures.possibleFramesPerSecond = slowest > 0.0 ? 1000.0 / slowest : 0.0;
    figures.limitedByGpu = figures.gpuMilliseconds > figures.cpuMilliseconds;

    figures.passes.reserve(m_passes.size());
    for (PassSums& sums : m_passes)
    {
        PassFigures& pass = figures.passes.emplace_back();
        pass.name = sums.name;
        pass.depth = sums.depth;
        if (sums.gpuFrames > 0)
        {
            pass.hasGpuTime = true;
            pass.gpuMilliseconds = sums.gpuMilliseconds / static_cast<f64>(sums.gpuFrames);
        }
        if (sums.cpuFrames > 0)
        {
            pass.hasCpuTime = true;
            pass.cpuMilliseconds = sums.cpuMilliseconds / static_cast<f64>(sums.cpuFrames);
        }
        // The name, the depth and the last frames stay: the next interval goes on from them.
        sums.gpuMilliseconds = 0.0;
        sums.gpuFrames = 0;
        sums.cpuMilliseconds = 0.0;
        sums.cpuFrames = 0;
    }

    m_timedFrames = 0;
    m_cpuMilliseconds = 0.0;
    m_gpuFrames = 0;
    m_gpuMilliseconds = 0.0;
    m_shownFrames = 0;
    m_latencyMilliseconds = 0.0;
    m_drawnFrames = 0;
    return figures;
}

u32 TimingAverages::passIndex(std::string_view name, u32 depth, u32 previous)
{
    const auto found = std::find_if(m_passes.begin(), m_passes.end(),
                                    [name](const PassSums& pass) { return pass.name == name; });
    if (found != m_passes.end())
    {
        return static_cast<u32>(found - m_passes.begin());
    }
    // Right after the pass that ran before it: a pass that starts running later, for example one turned on
    // from the panel, takes its place in the order of the frame instead of going to the end of the list.
    const u32 index = previous == kNoPass ? 0 : previous + 1;
    PassSums pass;
    pass.name = name;
    pass.depth = depth;
    m_passes.insert(m_passes.begin() + static_cast<std::ptrdiff_t>(index), std::move(pass));
    return index;
}

} // namespace kay::render
