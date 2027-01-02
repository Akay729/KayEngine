// SPDX-License-Identifier: MIT
#include "FrameStatistics.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <iterator>
#include <numeric>

#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::sandbox
{
namespace
{

// The mean of the first `count` of `milliseconds`.
[[nodiscard]] f64 meanOfFirst(const std::vector<f64>& milliseconds, usize count)
{
    const auto end = milliseconds.begin() + static_cast<std::ptrdiff_t>(count);
    return std::accumulate(milliseconds.begin(), end, 0.0) / static_cast<f64>(count);
}

// Logs a series and returns its mean; nothing is logged, and 0 returned, for an empty one.
f64 logTimes(std::string_view what, const std::vector<f64>& milliseconds, std::string_view note = {})
{
    const TimeSummary times = summarize(milliseconds);
    if (times.count > 0)
    {
        logInfo("{} over {} frames: mean {:.3f} ms, median {:.3f}, p95 {:.3f}, p99 {:.3f}, max {:.3f} ms{}",
                what, times.count, times.mean, times.median, times.p95, times.p99, times.max, note);
    }
    return times.mean;
}

// The frame rate the CPU and the GPU could sustain without waiting for the display: the slower of the two
// sets the pace. 0 when there is no time to go by.
[[nodiscard]] f64 possibleFps(f64 cpuMilliseconds, f64 gpuMilliseconds)
{
    const f64 slowest = std::max(cpuMilliseconds, gpuMilliseconds);
    return slowest > 0.0 ? 1000.0 / slowest : 0.0;
}

// A cell of a CSV: in quotes, with those inside it doubled.
[[nodiscard]] std::string quoted(std::string_view text)
{
    std::string cell = "\"";
    for (const char character : text)
    {
        cell += character;
        if (character == '"')
        {
            cell += character;
        }
    }
    return cell + '"';
}

void addLine(std::string& csv, std::string_view measure, std::string_view unit, std::string_view value)
{
    std::format_to(std::back_inserter(csv), "{},{},{}\n", quoted(measure), quoted(unit), quoted(value));
}

void addTimes(std::string& csv, std::string_view what, const std::vector<f64>& milliseconds)
{
    const TimeSummary times = summarize(milliseconds);
    if (times.count == 0)
    {
        return;
    }
    const auto add = [&](std::string_view figure, f64 value)
    {
        addLine(csv, std::format("{}, {}", what, figure), "ms", std::format("{:.4f}", value));
    };
    add("mean", times.mean);
    add("median", times.median);
    add("worst 1%", times.worst1Percent);
    add("worst 0.1%", times.worst01Percent);
}

} // namespace

TimeSummary summarize(std::vector<f64> milliseconds)
{
    TimeSummary result;
    if (milliseconds.empty())
    {
        return result;
    }
    std::ranges::sort(milliseconds, std::greater<>{}); // the slowest first
    const usize count = milliseconds.size();
    // Nearest rank: the smallest time that at least `percent` of the frames do not exceed.
    const auto percentile = [&](f64 percent)
    {
        const auto rank = static_cast<usize>(std::ceil(percent / 100.0 * static_cast<f64>(count)));
        return milliseconds[count - std::clamp<usize>(rank, 1, count)];
    };
    result.count = count;
    result.mean = meanOfFirst(milliseconds, count);
    result.median = percentile(50.0);
    result.p95 = percentile(95.0);
    result.p99 = percentile(99.0);
    result.max = milliseconds.front();
    result.worst1Percent = meanOfFirst(milliseconds, std::max<usize>(count / 100, 1));
    result.worst01Percent = meanOfFirst(milliseconds, std::max<usize>(count / 1000, 1));
    return result;
}

PassTimes& FrameStatistics::pass(std::string_view name)
{
    auto found = std::ranges::find(passTimes, name, &PassTimes::name);
    if (found == passTimes.end())
    {
        found = passTimes.insert(passTimes.end(), PassTimes{std::string(name), {}, {}});
    }
    return *found;
}

void FrameStatistics::reserve(usize frames)
{
    for (std::vector<f64>* const times : {&frameTimes, &cpuTimes, &gpuTimes, &latencies, &gameTimes,
                                          &physicsTimes, &cullingTimes, &viewTimes})
    {
        times->reserve(frames);
    }
}

void logFrameStatistics(const FrameStatistics& statistics, bool vsync, f64 frameRateLimit,
                        bool gpuTimersSupported)
{
    const std::string pacing = frameRateLimit > 0.0 ? std::format(" (vsync {}, limit {:.0f} fps)",
                                                                  vsync ? "on" : "off", frameRateLimit)
                                                    : std::format(" (vsync {})", vsync ? "on" : "off");
    const f64 frameMean = logTimes("Frame time", statistics.frameTimes, pacing);
    const f64 cpuMean = logTimes("CPU time", statistics.cpuTimes);
    const f64 gpuMean = logTimes("GPU time", statistics.gpuTimes);
    logTimes("Time from the input to the screen", statistics.latencies);
    logTimes("CPU time of the game", statistics.gameTimes);
    logTimes("CPU time of the physics", statistics.physicsTimes);
    logTimes("CPU time of the visible cells and the copy of the scene", statistics.viewTimes);
    logTimes("CPU time of the culling", statistics.cullingTimes);
    for (const PassTimes& pass : statistics.passTimes)
    {
        logTimes(std::format("GPU time of pass \"{}\"", pass.name), pass.gpuMilliseconds);
        logTimes(std::format("CPU time of pass \"{}\"", pass.name), pass.cpuMilliseconds,
                 pass.parts > 1 ? std::format(" (recorded in {} parts)", pass.parts) : std::string());
    }
    if (!gpuTimersSupported)
    {
        logInfo("GPU time: not available on this GPU");
    }
    if (frameMean > 0.0 && cpuMean > 0.0)
    {
        logInfo("Frame rate: {:.0f} fps on screen, {:.0f} possible (limited by the {})", 1000.0 / frameMean,
                possibleFps(cpuMean, gpuMean), cpuMean >= gpuMean ? "CPU" : "GPU");
    }
}

bool writeCsv(const std::filesystem::path& file, std::span<const RunFact> facts,
              const FrameStatistics& statistics)
{
    std::string csv = "measure,unit,value\n";
    for (const RunFact& fact : facts)
    {
        addLine(csv, fact.measure, fact.unit, fact.value);
    }
    addTimes(csv, "frame", statistics.frameTimes);
    addTimes(csv, "cpu frame", statistics.cpuTimes);
    addTimes(csv, "gpu frame", statistics.gpuTimes);
    addTimes(csv, "input to screen", statistics.latencies);
    addTimes(csv, "cpu game", statistics.gameTimes);
    addTimes(csv, "cpu physics", statistics.physicsTimes);
    addTimes(csv, "cpu visible cells and scene copy", statistics.viewTimes);
    addTimes(csv, "cpu culling", statistics.cullingTimes);
    for (const PassTimes& pass : statistics.passTimes)
    {
        addTimes(csv, std::format("gpu pass {}", pass.name), pass.gpuMilliseconds);
        addTimes(csv, std::format("cpu pass {}", pass.name), pass.cpuMilliseconds);
    }
    return writeBinaryFile(file, std::as_bytes(std::span(csv))); // logged
}

} // namespace kay::sandbox
