// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"

namespace kay
{
/// Nanoseconds on the monotonic clock (std::chrono::steady_clock). The origin is arbitrary: only the
/// difference between two readings is meaningful.
[[nodiscard]] u64 monotonicNanoseconds();

/// Measures elapsed time on the monotonic clock.
class Stopwatch
{
public:
    /// Starts measuring immediately.
    Stopwatch();

    /// Restarts the measurement from now.
    void reset();

    /// Time since construction or the last reset().
    [[nodiscard]] u64 elapsedNanoseconds() const;
    [[nodiscard]] f64 elapsedSeconds() const;
    [[nodiscard]] f64 elapsedMilliseconds() const;

private:
    u64 m_start;
};
} // namespace kay
