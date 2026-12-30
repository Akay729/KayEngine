// SPDX-License-Identifier: MIT
// The last frames of the debug panel (kay::render::FrameHistory), fed with times made up by the tests: no GPU
// needed.
#include <array>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/render/FrameHistory.h"
#include "kay/rhi/Device.h"

namespace
{

using doctest::Approx;
using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::render::FrameHistory;
using kay::render::FrameTime;
using kay::render::FrameTimeFigures;
using kay::rhi::FrameTimings;

// The times of finished frame `number`, in milliseconds; nothing for a time the frame does not have.
[[nodiscard]] FrameTimings frame(u64 number, std::optional<f64> interval, f64 cpu = 1.0,
                                 std::optional<f64> gpu = 2.0)
{
    FrameTimings timings;
    timings.frameNumber = number;
    timings.intervalAvailable = interval.has_value();
    timings.intervalMilliseconds = interval.value_or(0.0);
    timings.cpuMilliseconds = cpu;
    timings.gpuTimesAvailable = gpu.has_value();
    timings.gpuMilliseconds = gpu.value_or(0.0);
    return timings;
}

} // namespace

TEST_CASE("render::FrameHistory: empty, it has no frames and no figures")
{
    const FrameHistory history;
    CHECK(history.frameCount() == 0u);
    const FrameTimeFigures figures = history.figures(FrameTime::Interval);
    CHECK(figures.frames == 0u);
    CHECK(figures.medianMilliseconds == 0.0);
    CHECK(figures.p99Milliseconds == 0.0);
    CHECK(figures.maxMilliseconds == 0.0);
    CHECK(history.framesOver(FrameTime::Interval, 0.0) == 0u);
    std::array<f32, 3> columns{7.0f, 7.0f, 7.0f};
    history.columnMaxima(FrameTime::Interval, columns);
    CHECK(columns == std::array<f32, 3>{0.0f, 0.0f, 0.0f});
}

TEST_CASE("render::FrameHistory: every finished frame counts once, with the times it has")
{
    FrameHistory history;
    history.addFrameTimings(FrameTimings{}); // frame 0: none finished yet
    CHECK(history.frameCount() == 0u);
    history.addFrameTimings(frame(1, std::nullopt, 5.0, 6.0));
    history.addFrameTimings(frame(1, std::nullopt, 5.0, 6.0));
    history.addFrameTimings(frame(2, 16.0, 3.0, std::nullopt));
    history.addFrameTimings(frame(2, 16.0, 3.0, std::nullopt));
    REQUIRE(history.frameCount() == 2u);

    CHECK_FALSE(history.milliseconds(FrameTime::Interval, 0).has_value());
    CHECK(history.milliseconds(FrameTime::Cpu, 0) == std::optional(5.0));
    CHECK(history.milliseconds(FrameTime::Gpu, 0) == std::optional(6.0));
    CHECK(history.milliseconds(FrameTime::Interval, 1) == std::optional(16.0));
    CHECK(history.milliseconds(FrameTime::Cpu, 1) == std::optional(3.0));
    CHECK_FALSE(history.milliseconds(FrameTime::Gpu, 1).has_value());

    // A time a frame does not have is left out of the figures: it does not count as zero.
    CHECK(history.figures(FrameTime::Interval).frames == 1u);
    CHECK(history.figures(FrameTime::Interval).medianMilliseconds == 16.0);
    CHECK(history.figures(FrameTime::Cpu).frames == 2u);
    CHECK(history.figures(FrameTime::Gpu).frames == 1u);
    CHECK(history.framesOver(FrameTime::Interval, -5.0) == 1u);
}

TEST_CASE("render::FrameHistory: percentiles and late frames of known sequences")
{
    FrameHistory history;
    SUBCASE("1 to 100 ms, out of order")
    {
        // 37 and 100 have no common factor: every value from 1 to 100 comes once.
        for (u32 i = 0; i < 100; ++i)
        {
            history.addFrameTimings(frame(i + 1, 1.0 + (i * 37) % 100));
        }
        const FrameTimeFigures figures = history.figures(FrameTime::Interval);
        CHECK(figures.frames == 100u);
        CHECK(figures.medianMilliseconds == 50.0);
        CHECK(figures.p99Milliseconds == 99.0);
        CHECK(figures.maxMilliseconds == 100.0);
        // Over the limit, not at it.
        CHECK(history.framesOver(FrameTime::Interval, 40.0) == 60u);
        CHECK(history.framesOver(FrameTime::Interval, 99.5) == 1u);
        CHECK(history.framesOver(FrameTime::Interval, 100.0) == 0u);
    }
    SUBCASE("one frame")
    {
        history.addFrameTimings(frame(1, 7.0));
        const FrameTimeFigures figures = history.figures(FrameTime::Interval);
        CHECK(figures.medianMilliseconds == 7.0);
        CHECK(figures.p99Milliseconds == 7.0);
        CHECK(figures.maxMilliseconds == 7.0);
    }
    SUBCASE("stutters in a full history")
    {
        // 6 slow frames of 600 are exactly 1%: the 99th percentile is still a normal frame. With 7 it is
        // slow.
        for (u32 i = 0; i < FrameHistory::kFrameCount; ++i)
        {
            history.addFrameTimings(frame(i + 1, i % 100 == 50 ? 50.0 : 16.0));
        }
        CHECK(history.figures(FrameTime::Interval).medianMilliseconds == 16.0);
        CHECK(history.figures(FrameTime::Interval).p99Milliseconds == 16.0);
        CHECK(history.figures(FrameTime::Interval).maxMilliseconds == 50.0);
        CHECK(history.framesOver(FrameTime::Interval, 20.0) == 6u);
        history.addFrameTimings(frame(FrameHistory::kFrameCount + 1, 50.0));
        CHECK(history.figures(FrameTime::Interval).p99Milliseconds == 50.0);
        CHECK(history.framesOver(FrameTime::Interval, 20.0) == 7u);
    }
}

TEST_CASE("render::FrameHistory: once full, a new frame takes the place of the oldest")
{
    FrameHistory history;
    constexpr u32 kExtra = 250;
    for (u32 number = 1; number <= FrameHistory::kFrameCount + kExtra; ++number)
    {
        history.addFrameTimings(frame(number, static_cast<f64>(number)));
    }
    REQUIRE(history.frameCount() == FrameHistory::kFrameCount);
    for (const u32 index : {0u, 1u, 349u, 350u, FrameHistory::kFrameCount - 1})
    {
        CAPTURE(index);
        CHECK(history.milliseconds(FrameTime::Interval, index) == std::optional(1.0 + kExtra + index));
    }
    CHECK(history.figures(FrameTime::Interval).maxMilliseconds == FrameHistory::kFrameCount + kExtra);
    CHECK(history.framesOver(FrameTime::Interval, kExtra) == FrameHistory::kFrameCount);
}

TEST_CASE("render::FrameHistory: the columns of a graph keep every slow frame, and their height as they move")
{
    FrameHistory history;
    constexpr u32 kColumns = FrameHistory::kFrameCount / 2;
    std::vector<f32> columns(kColumns);

    // The newest frame is on the right, and the columns without frames are empty.
    history.addFrameTimings(frame(1, 30.0));
    history.columnMaxima(FrameTime::Interval, columns);
    CHECK(columns[kColumns - 1] == 30.0f);
    CHECK(columns[kColumns - 2] == 0.0f);
    history.addFrameTimings(frame(2, 10.0));
    history.addFrameTimings(frame(3, 11.0));
    history.columnMaxima(FrameTime::Interval, columns);
    CHECK(columns[kColumns - 1] == 11.0f);
    CHECK(columns[kColumns - 2] == 30.0f);
    CHECK(columns[kColumns - 3] == 0.0f);

    // One slow frame among fast ones, long after the ring has wrapped around: from when it enters the graph
    // to when it leaves, exactly one column is as high as that frame.
    u64 number = 3;
    const auto addFast = [&history, &number](u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            history.addFrameTimings(frame(++number, 5.0));
        }
    };
    for (const u32 before : {1000u, 1u}) // the slow frame is the second of its column, then the first
    {
        CAPTURE(before);
        addFast(before);
        history.addFrameTimings(frame(++number, 40.0));
        u32 shown = 0;
        for (u32 after = 0; after < FrameHistory::kFrameCount + 4; ++after)
        {
            history.columnMaxima(FrameTime::Interval, columns);
            u32 slowColumns = 0;
            u32 otherColumns = 0;
            for (const f32 column : columns)
            {
                slowColumns += column == 40.0f ? 1 : 0;
                otherColumns += column == 5.0f ? 1 : 0;
            }
            CHECK(slowColumns <= 1u);
            CHECK(slowColumns + otherColumns == kColumns);
            // Without gaps: once it has left it does not come back.
            CHECK((slowColumns == 0 || shown == after));
            shown += slowColumns;
            addFast(1);
        }
        CHECK(shown >= FrameHistory::kFrameCount - 1);
        CHECK(shown <= FrameHistory::kFrameCount);
    }

    // A time that no frame has: no columns.
    FrameHistory untimed;
    untimed.addFrameTimings(frame(1, std::nullopt, 1.0, std::nullopt));
    untimed.columnMaxima(FrameTime::Gpu, columns);
    CHECK(columns[kColumns - 1] == 0.0f);
}
