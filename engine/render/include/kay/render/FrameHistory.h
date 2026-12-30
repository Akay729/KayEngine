// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <span>

#include "kay/core/Types.h"

namespace kay::rhi
{
struct FrameTimings;
}

namespace kay::render
{

// The times a FrameHistory keeps of every frame.
enum class FrameTime : u8
{
    Interval, // between two frames: rhi::FrameTimings::intervalMilliseconds
    Cpu,      // rhi::FrameTimings::cpuMilliseconds
    Gpu,      // rhi::FrameTimings::gpuMilliseconds
};
inline constexpr std::array kFrameTimes = {FrameTime::Interval, FrameTime::Cpu, FrameTime::Gpu};

// Figures of one of the times over the frames of a FrameHistory; all zero when no frame has it. The
// percentiles are nearest ranks: the smallest time that at least that share of the frames does not exceed.
struct FrameTimeFigures
{
    u32 frames = 0; // frames that have this time
    f64 medianMilliseconds = 0.0;
    f64 p99Milliseconds = 0.0; // the slowest 1% of the frames take this long or longer
    f64 maxMilliseconds = 0.0;
};

// The times of the last kFrameCount finished frames, one by one, for the graphs of the debug panel
// (DebugPanel): an average hides the single slow frame that the eye sees as a stutter. It needs no GPU, so it
// can be tested with times made up on the spot.
class FrameHistory
{
public:
    static constexpr u32 kFrameCount = 600; // ten seconds at 60 fps

    // Adds the times of a finished frame (rhi::Device::frameTimings), in place of the oldest once the history
    // is full. The device reports the same frame until the next one finishes: a frame already added is
    // ignored, and so is frame 0 (none finished yet).
    void addFrameTimings(const rhi::FrameTimings& timings);

    // Frames in the history, at most kFrameCount.
    [[nodiscard]] u32 frameCount() const { return m_frameCount; }
    // One of the times of a frame, from 0 for the oldest to frameCount() - 1 for the newest. Nothing when the
    // frame does not have it: no interval after a skipped frame, no GPU time where the GPU cannot be timed.
    [[nodiscard]] std::optional<f64> milliseconds(FrameTime time, u32 frame) const;
    [[nodiscard]] FrameTimeFigures figures(FrameTime time) const;
    // How many frames took longer than `limitMilliseconds`.
    [[nodiscard]] u32 framesOver(FrameTime time, f64 limitMilliseconds) const;
    // The history as the columns of a graph narrower than kFrameCount pixels, newest last. Every column holds
    // the longest time of its kFrameCount / columns.size() frames, so that no slow frame goes missing, and 0
    // without any. A frame stays with the same neighbours while the graph scrolls: the columns do not change
    // height as they move. The number of columns must divide kFrameCount.
    void columnMaxima(FrameTime time, std::span<f32> columns) const;

private:
    // Where frame `frame`, counted from the oldest, is in the arrays.
    [[nodiscard]] u32 slot(u32 frame) const;

    // One array for each FrameTime, used as rings; kNoTime for a frame without that time.
    static constexpr f32 kNoTime = -1.0f;
    std::array<std::array<f32, kFrameCount>, kFrameTimes.size()> m_milliseconds{};
    u32 m_frameCount = 0;
    u64 m_addedFrames = 0; // all the frames added so far: the next one goes to this, modulo kFrameCount
    u64 m_lastFrame = 0;   // rhi::FrameTimings::frameNumber of the last frame added
};

} // namespace kay::render
