// SPDX-License-Identifier: MIT
#include "kay/render/FrameHistory.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

#include "kay/core/Assert.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

void FrameHistory::addFrameTimings(const rhi::FrameTimings& timings)
{
    if (timings.frameNumber == 0 || timings.frameNumber == m_lastFrame)
    {
        return;
    }
    m_lastFrame = timings.frameNumber;
    const auto store = [this, index = m_addedFrames % kFrameCount](FrameTime time, bool available, f64 value)
    {
        m_milliseconds[static_cast<usize>(time)][index] = available ? static_cast<f32>(value) : kNoTime;
    };
    store(FrameTime::Interval, timings.intervalAvailable, timings.intervalMilliseconds);
    store(FrameTime::Cpu, true, timings.cpuMilliseconds);
    store(FrameTime::Gpu, timings.gpuTimesAvailable, timings.gpuMilliseconds);
    ++m_addedFrames;
    m_frameCount = std::min(m_frameCount + 1, kFrameCount);
}

std::optional<f64> FrameHistory::milliseconds(FrameTime time, u32 frame) const
{
    KAY_ASSERT(frame < m_frameCount);
    const f32 value = m_milliseconds[static_cast<usize>(time)][slot(frame)];
    return value == kNoTime ? std::nullopt : std::optional(static_cast<f64>(value));
}

FrameTimeFigures FrameHistory::figures(FrameTime time) const
{
    std::array<f32, kFrameCount> sorted{};
    u32 count = 0;
    // The order does not matter here, and the ring fills from its start: no need for slot().
    for (const f32 value : std::span(m_milliseconds[static_cast<usize>(time)]).first(m_frameCount))
    {
        if (value != kNoTime)
        {
            sorted[count++] = value;
        }
    }
    FrameTimeFigures figures;
    figures.frames = count;
    if (count == 0)
    {
        return figures;
    }
    std::sort(sorted.begin(), sorted.begin() + count);
    // The rank in whole numbers: 0.99 has no exact floating-point value, and could round one rank up.
    const auto percentile = [&sorted, count](u32 percent)
    {
        return static_cast<f64>(sorted[(percent * count + 99) / 100 - 1]);
    };
    figures.medianMilliseconds = percentile(50);
    figures.p99Milliseconds = percentile(99);
    figures.maxMilliseconds = percentile(100);
    return figures;
}

u32 FrameHistory::framesOver(FrameTime time, f64 limitMilliseconds) const
{
    const auto frames = std::span(m_milliseconds[static_cast<usize>(time)]).first(m_frameCount);
    return static_cast<u32>(
        std::count_if(frames.begin(), frames.end(), [limitMilliseconds](f32 value)
                      { return value != kNoTime && static_cast<f64>(value) > limitMilliseconds; }));
}

void FrameHistory::columnMaxima(FrameTime time, std::span<f32> columns) const
{
    KAY_ASSERT_MSG(!columns.empty() && kFrameCount % columns.size() == 0,
                   "The columns must divide the frames of the history");
    std::fill(columns.begin(), columns.end(), 0.0f);
    if (m_frameCount == 0)
    {
        return;
    }
    // The frames are grouped by their number since the first one added, not by their age, so a frame never
    // changes group. The newest group fills up on the right; when it is not full, neither is the oldest one
    // left in the ring, and there is no column for it.
    const u64 framesPerColumn = kFrameCount / columns.size();
    const u64 newestGroup = (m_addedFrames - 1) / framesPerColumn;
    for (u32 frame = 0; frame < m_frameCount; ++frame)
    {
        const u64 group = (m_addedFrames - m_frameCount + frame) / framesPerColumn;
        const u64 age = newestGroup - group;
        if (age < columns.size())
        {
            f32& column = columns[columns.size() - 1 - age];
            column = std::max(column, m_milliseconds[static_cast<usize>(time)][slot(frame)]);
        }
    }
}

u32 FrameHistory::slot(u32 frame) const
{
    return static_cast<u32>((m_addedFrames - m_frameCount + frame) % kFrameCount);
}

} // namespace kay::render
