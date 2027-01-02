// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::rhi
{
struct FrameTimings;
}

namespace kay::render
{

// The times of one pass, averaged over an interval (FrameFigures::passes).
struct PassFigures
{
    std::string name;
    u32 depth = 0; // timers open around the pass's GPU timer: 0 for a pass of a RenderGraph
    // Average over the frames of the interval in which the pass ran; false when it did not run in any of
    // them (or the GPU cannot time its work).
    bool hasGpuTime = false;
    f64 gpuMilliseconds = 0.0;
    bool hasCpuTime = false;
    f64 cpuMilliseconds = 0.0;
};

// The figures of an interval of the frame loop (TimingAverages::takeAverages).
struct FrameFigures
{
    f64 framesPerSecond = 0.0;     // frames drawn per second
    u32 timedFrames = 0;           // finished frames whose times went into the averages below
    f64 cpuMilliseconds = 0.0;     // average of rhi::FrameTimings::cpuMilliseconds
    bool hasGpuTime = false;       // the GPU timed at least one of those frames
    f64 gpuMilliseconds = 0.0;     // average of rhi::FrameTimings::gpuMilliseconds over the frames it timed
    bool hasLatency = false;       // a frame of the interval was seen on the screen
    f64 latencyMilliseconds = 0.0; // average of rhi::FrameTimings::latencyMilliseconds over those frames
    // Frames per second the machine could reach without waiting for the display: the slower of the CPU and
    // the GPU sets the pace. 0 without timed frames.
    f64 possibleFramesPerSecond = 0.0;
    bool limitedByGpu = false; // the GPU is the slower of the two
    // Every pass seen so far, in the order they run; those that did not run in the interval have no times.
    std::vector<PassFigures> passes;
};

// The CPU time of one pass (TimingAverages::addPassCpuTimes).
struct PassCpuTime
{
    std::string_view name;
    f64 milliseconds = 0.0;
};

// Sums the times of the frame loop over an interval and turns them into averages, for the debug panel
// (DebugPanel). It needs no GPU, so it can be tested with times made up on the spot.
class TimingAverages
{
public:
    // Adds the times of a finished frame (rhi::Device::frameTimings), its GPU timers as times of passes. The
    // device reports the same frame until the next one finishes: a frame already added is ignored, and so is
    // frame 0 (none finished yet).
    void addFrameTimings(const rhi::FrameTimings& timings);
    // Adds the CPU times of one frame's passes (RenderGraph::passCpuMilliseconds), in the order they ran.
    void addPassCpuTimes(std::span<const PassCpuTime> passes);
    // Counts a frame drawn, for the frames per second.
    void addDrawnFrame();
    // The averages of what was added since the previous call, over an interval of `seconds`; then the sums
    // start again from zero. The passes seen so far stay in the list.
    [[nodiscard]] FrameFigures takeAverages(f64 seconds);

private:
    struct PassSums
    {
        std::string name;
        u32 depth = 0;
        f64 gpuMilliseconds = 0.0;
        u32 gpuFrames = 0;    // frames of the interval in which the GPU timed the pass
        u64 lastGpuFrame = 0; // the last of them, so that a pass timed twice in a frame counts once
        f64 cpuMilliseconds = 0.0;
        u32 cpuFrames = 0;
        u64 lastCpuFrame = 0; // value of m_cpuFrameCount
    };

    // Index of the pass called `name` in m_passes. A new pass goes right after the pass at index `previous`,
    // the one that ran before it in the same frame, or first when previous is kNoPass.
    [[nodiscard]] u32 passIndex(std::string_view name, u32 depth, u32 previous);

    static constexpr u32 kNoPass = ~0u;

    std::vector<PassSums> m_passes;
    u64 m_lastFrame = 0; // rhi::FrameTimings::frameNumber of the last frame added
    u32 m_timedFrames = 0;
    f64 m_cpuMilliseconds = 0.0;
    u32 m_gpuFrames = 0;
    f64 m_gpuMilliseconds = 0.0;
    u32 m_shownFrames = 0;
    f64 m_latencyMilliseconds = 0.0;
    u32 m_drawnFrames = 0;
    u64 m_cpuFrameCount = 0; // calls of addPassCpuTimes
};

} // namespace kay::render
