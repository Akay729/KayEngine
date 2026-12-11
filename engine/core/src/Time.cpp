// SPDX-License-Identifier: MIT
#include "kay/core/Time.h"

#include <chrono>

namespace kay
{
u64 monotonicNanoseconds()
{
    const auto sinceEpoch = std::chrono::steady_clock::now().time_since_epoch();
    // The steady clock's epoch is in the past (boot time on Linux), so the count is never negative.
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(sinceEpoch).count());
}

Stopwatch::Stopwatch() : m_start(monotonicNanoseconds()) {}

void Stopwatch::reset()
{
    m_start = monotonicNanoseconds();
}

u64 Stopwatch::elapsedNanoseconds() const
{
    return monotonicNanoseconds() - m_start;
}

f64 Stopwatch::elapsedSeconds() const
{
    return static_cast<f64>(elapsedNanoseconds()) / 1e9;
}

f64 Stopwatch::elapsedMilliseconds() const
{
    return static_cast<f64>(elapsedNanoseconds()) / 1e6;
}
} // namespace kay
