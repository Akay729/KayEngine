// SPDX-License-Identifier: MIT
// The averages of the debug panel (kay::render::TimingAverages), fed with times made up by the tests: no GPU
// needed.
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/render/TimingAverages.h"
#include "kay/rhi/Device.h"

namespace
{

using doctest::Approx;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::render::FrameFigures;
using kay::render::PassCpuTime;
using kay::render::PassFigures;
using kay::render::TimingAverages;
using kay::rhi::FrameTimings;
using kay::rhi::GpuTimerResult;

// The times of finished frame `number`; without a GPU time, the GPU could not time it.
[[nodiscard]] FrameTimings frame(u64 number, f64 cpuMilliseconds, std::optional<f64> gpuMilliseconds,
                                 std::vector<GpuTimerResult> timers = {})
{
    FrameTimings timings;
    timings.frameNumber = number;
    timings.cpuMilliseconds = cpuMilliseconds;
    timings.gpuTimesAvailable = gpuMilliseconds.has_value();
    timings.gpuMilliseconds = gpuMilliseconds.value_or(0.0);
    timings.timers = std::move(timers);
    return timings;
}

[[nodiscard]] const PassFigures* findPass(const FrameFigures& figures, const std::string& name)
{
    for (const PassFigures& pass : figures.passes)
    {
        if (pass.name == name)
        {
            return &pass;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("render::TimingAverages: frame times, frames per second and the slower of CPU and GPU")
{
    TimingAverages averages;
    averages.addFrameTimings(frame(1, 1.0, 2.0));
    averages.addFrameTimings(frame(2, 3.0, 4.0));
    for (int drawn = 0; drawn < 3; ++drawn)
    {
        averages.addDrawnFrame();
    }

    const FrameFigures figures = averages.takeAverages(0.5);
    CHECK(figures.framesPerSecond == Approx(6.0));
    CHECK(figures.timedFrames == 2u);
    CHECK(figures.cpuMilliseconds == Approx(2.0));
    CHECK(figures.hasGpuTime);
    CHECK(figures.gpuMilliseconds == Approx(3.0));
    CHECK(figures.possibleFramesPerSecond == Approx(1000.0 / 3.0));
    CHECK(figures.limitedByGpu);

    // The next interval starts from zero.
    const FrameFigures empty = averages.takeAverages(1.0);
    CHECK(empty.framesPerSecond == 0.0);
    CHECK(empty.timedFrames == 0u);
    CHECK(empty.cpuMilliseconds == 0.0);
    CHECK_FALSE(empty.hasGpuTime);
    CHECK(empty.possibleFramesPerSecond == 0.0);
    CHECK_FALSE(empty.limitedByGpu);
}

TEST_CASE("render::TimingAverages: a frame counts once, and the GPU time comes from the frames that have it")
{
    TimingAverages averages;
    averages.addFrameTimings(frame(0, 100.0, 100.0)); // no frame has finished yet
    averages.addFrameTimings(frame(5, 2.0, 1.0));
    averages.addFrameTimings(frame(5, 2.0, 1.0)); // the device reports a frame until the next one finishes
    averages.addFrameTimings(frame(6, 4.0, std::nullopt));

    const FrameFigures figures = averages.takeAverages(1.0);
    CHECK(figures.timedFrames == 2u);
    CHECK(figures.cpuMilliseconds == Approx(3.0));
    CHECK(figures.hasGpuTime);
    CHECK(figures.gpuMilliseconds == Approx(1.0));
    CHECK(figures.possibleFramesPerSecond == Approx(1000.0 / 3.0));
    CHECK_FALSE(figures.limitedByGpu);
}

TEST_CASE(
    "render::TimingAverages: each pass is averaged over the frames it ran in, in the order of the frame")
{
    TimingAverages averages;
    averages.addFrameTimings(frame(1, 1.0, 3.0, {{"A", 1.0, 0}, {"B", 2.0, 0}}));
    // C starts running between A and B.
    averages.addFrameTimings(frame(2, 1.0, 8.0, {{"A", 3.0, 0}, {"C", 1.0, 0}, {"B", 4.0, 0}}));
    const std::array<PassCpuTime, 2> firstCpu = {PassCpuTime{"A", 0.5}, PassCpuTime{"B", 0.25}};
    const std::array<PassCpuTime, 1> secondCpu = {PassCpuTime{"A", 1.5}};
    averages.addPassCpuTimes(firstCpu);
    averages.addPassCpuTimes(secondCpu);

    const FrameFigures figures = averages.takeAverages(1.0);
    REQUIRE(figures.passes.size() == 3);
    CHECK(figures.passes[0].name == "A");
    CHECK(figures.passes[1].name == "C");
    CHECK(figures.passes[2].name == "B");
    const PassFigures& a = figures.passes[0];
    CHECK(a.hasGpuTime);
    CHECK(a.gpuMilliseconds == Approx(2.0));
    CHECK(a.hasCpuTime);
    CHECK(a.cpuMilliseconds == Approx(1.0));
    const PassFigures& c = figures.passes[1];
    CHECK(c.gpuMilliseconds == Approx(1.0)); // it ran in one frame of two
    CHECK_FALSE(c.hasCpuTime);
    const PassFigures& b = figures.passes[2];
    CHECK(b.gpuMilliseconds == Approx(3.0));
    CHECK(b.cpuMilliseconds == Approx(0.25));

    // The passes stay listed, in the same order, without times while they do not run.
    averages.addFrameTimings(frame(3, 1.0, 1.0, {{"A", 1.0, 0}}));
    const FrameFigures next = averages.takeAverages(1.0);
    REQUIRE(next.passes.size() == 3);
    CHECK(next.passes[0].name == "A");
    CHECK(next.passes[0].hasGpuTime);
    CHECK(next.passes[1].name == "C");
    CHECK_FALSE(next.passes[1].hasGpuTime);
    CHECK_FALSE(next.passes[1].hasCpuTime);
    CHECK(next.passes[2].name == "B");
    CHECK_FALSE(next.passes[2].hasGpuTime);
}

TEST_CASE("render::TimingAverages: the latency is that of the frames seen on the screen")
{
    TimingAverages averages;
    FrameTimings timings;
    timings.frameNumber = 1;
    averages.addFrameTimings(timings);
    CHECK_FALSE(averages.takeAverages(1.0).hasLatency);

    timings.frameNumber = 2;
    timings.latencyAvailable = true;
    timings.latencyMilliseconds = 30.0;
    averages.addFrameTimings(timings);
    timings.frameNumber = 3;
    timings.latencyMilliseconds = 20.0;
    averages.addFrameTimings(timings);
    timings.frameNumber = 4;
    timings.latencyAvailable = false;
    averages.addFrameTimings(timings);
    const kay::render::FrameFigures figures = averages.takeAverages(1.0);
    CHECK(figures.hasLatency);
    CHECK(figures.latencyMilliseconds == doctest::Approx(25.0));
    CHECK_FALSE(averages.takeAverages(1.0).hasLatency);
}

TEST_CASE("render::TimingAverages: a timer seen twice in a frame adds up, and nested timers keep their depth")
{
    TimingAverages averages;
    averages.addFrameTimings(frame(1, 1.0, 6.0, {{"Frame", 5.0, 0}, {"Shadow", 1.0, 1}, {"Shadow", 1.5, 1}}));
    averages.addFrameTimings(frame(2, 1.0, 6.0, {{"Frame", 5.0, 0}, {"Shadow", 0.5, 1}}));

    const FrameFigures figures = averages.takeAverages(1.0);
    const PassFigures* frameTimer = findPass(figures, "Frame");
    const PassFigures* shadow = findPass(figures, "Shadow");
    REQUIRE(frameTimer != nullptr);
    REQUIRE(shadow != nullptr);
    CHECK(frameTimer->depth == 0u);
    CHECK(shadow->depth == 1u);
    // 2.5 ms in the first frame, 0.5 in the second.
    CHECK(shadow->gpuMilliseconds == Approx(1.5));
    CHECK(figures.passes.size() == 2);
}
