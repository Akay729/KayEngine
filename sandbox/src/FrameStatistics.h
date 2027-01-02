// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::sandbox
{

// What a series of times comes to, in milliseconds.
struct TimeSummary
{
    usize count = 0;
    f64 mean = 0.0;
    f64 median = 0.0;
    f64 p95 = 0.0; // the smallest time that 95% of the frames do not exceed
    f64 p99 = 0.0;
    f64 max = 0.0;
    // The mean of the slowest frames, one in a hundred and one in a thousand, and one at least: the stutters,
    // which the mean of them all hides.
    f64 worst1Percent = 0.0;
    f64 worst01Percent = 0.0;
};

// All zero for an empty series.
[[nodiscard]] TimeSummary summarize(std::vector<f64> milliseconds);

// The times of one pass of the render graph, in milliseconds.
struct PassTimes
{
    std::string name;
    std::vector<f64> gpuMilliseconds; // its GPU timer, in the frames the GPU timed
    std::vector<f64> cpuMilliseconds; // RenderGraph::passCpuMilliseconds
    u32 parts = 1;                    // RenderGraph::passParts of the last frame
};

// The times collected with --frames, kept for the statistics at exit, in milliseconds.
struct FrameStatistics
{
    std::vector<f64> frameTimes;   // between consecutive drawn frames
    std::vector<f64> cpuTimes;     // FrameTimings::cpuMilliseconds
    std::vector<f64> gpuTimes;     // FrameTimings::gpuMilliseconds, when the GPU can time its work
    std::vector<f64> latencies;    // FrameTimings::latencyMilliseconds, when a frame was seen on the screen
    std::vector<f64> gameTimes;    // the steps of the game and the interpolation, on the CPU
    std::vector<f64> physicsTimes; // of which the physics
    std::vector<f64> cullingTimes; // Renderer::cullingMilliseconds
    std::vector<f64> viewTimes;    // the visible cells and the copy of the scene, on the CPU
    std::vector<PassTimes> passTimes; // the passes, in order of appearance

    [[nodiscard]] PassTimes& pass(std::string_view name);
    // Room for the times of `frames` frames: collecting them then allocates nothing for those of the frame.
    void reserve(usize frames);
};

// Logs the statistics of the frame, CPU and GPU times, then the frame rate on screen and the one the machine
// could reach. `frameRateLimit` is the device's at exit, 0 without one.
void logFrameStatistics(const FrameStatistics& statistics, bool vsync, f64 frameRateLimit,
                        bool gpuTimersSupported);

// A fact about a run that is not a series of times: how much memory it took, which GPU it ran on.
struct RunFact
{
    std::string measure; // "video memory"
    std::string unit;    // "MiB"; empty for a text
    std::string value;
};

// Writes the facts, then the statistics, in a CSV of three columns: measure, unit, value. Each series of
// times takes a line for each figure, for example "gpu frame, mean", "gpu frame, worst 1%" and
// "gpu pass Lighting, median". An empty series takes none. False (logged) when the file cannot be written.
[[nodiscard]] bool writeCsv(const std::filesystem::path& file, std::span<const RunFact> facts,
                            const FrameStatistics& statistics);

} // namespace kay::sandbox
