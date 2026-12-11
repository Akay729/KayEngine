// SPDX-License-Identifier: MIT
// Tests for the monotonic clock and Stopwatch. Every check is either a lower bound guaranteed by sleep_for()
// or a bracket between two clock reads, so a busy machine cannot make them flaky.

#include <chrono>
#include <thread>

#include <doctest/doctest.h>

#include "kay/core/Time.h"
#include "kay/core/Types.h"

namespace
{

constexpr std::chrono::milliseconds kSleep{20};
constexpr kay::u64 kNanosecondsPerMillisecond = 1'000'000;

} // namespace

TEST_CASE("Time: monotonicNanoseconds never goes backwards and counts nanoseconds")
{
    kay::u64 previous = kay::monotonicNanoseconds();
    kay::u32 backwardSteps = 0;
    for (int i = 0; i < 10'000; ++i)
    {
        const kay::u64 now = kay::monotonicNanoseconds();
        if (now < previous)
        {
            ++backwardSteps;
        }
        previous = now;
    }
    CHECK(backwardSteps == 0u);

    // sleep_for() waits at least the requested time on a steady clock, so a wrong unit fails here.
    const kay::u64 before = kay::monotonicNanoseconds();
    std::this_thread::sleep_for(kSleep);
    const kay::u64 after = kay::monotonicNanoseconds();
    REQUIRE(after >= before);
    CHECK(after - before >= kNanosecondsPerMillisecond);
}

TEST_CASE("Time: Stopwatch measures elapsed time and restarts on reset()")
{
    kay::Stopwatch stopwatch;
    const kay::u64 atStart = stopwatch.elapsedNanoseconds();
    std::this_thread::sleep_for(kSleep);
    const kay::u64 afterSleep = stopwatch.elapsedNanoseconds();
    REQUIRE(afterSleep >= atStart);
    CHECK(afterSleep - atStart >= kNanosecondsPerMillisecond);

    // Each accessor reads the clock between low and high; the 1 us slack absorbs floating-point rounding.
    const kay::u64 low = stopwatch.elapsedNanoseconds();
    const kay::f64 seconds = stopwatch.elapsedSeconds();
    const kay::f64 milliseconds = stopwatch.elapsedMilliseconds();
    const kay::u64 high = stopwatch.elapsedNanoseconds();
    const kay::f64 lowNs = static_cast<kay::f64>(low) - 1000.0;
    const kay::f64 highNs = static_cast<kay::f64>(high) + 1000.0;
    CHECK(seconds * 1e9 >= lowNs);
    CHECK(seconds * 1e9 <= highNs);
    CHECK(milliseconds * 1e6 >= lowNs);
    CHECK(milliseconds * 1e6 <= highNs);

    // After reset() the stopwatch cannot report more than the time spent around the call (microseconds,
    // far below the 20 ms measured before).
    const kay::u64 beforeReset = kay::monotonicNanoseconds();
    stopwatch.reset();
    const kay::u64 sinceReset = stopwatch.elapsedNanoseconds();
    const kay::u64 window = kay::monotonicNanoseconds() - beforeReset;
    CHECK(sinceReset <= window);
}
