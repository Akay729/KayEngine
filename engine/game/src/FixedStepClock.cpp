// SPDX-License-Identifier: MIT
#include "kay/game/FixedStepClock.h"

#include <algorithm>
#include <utility>

#include "kay/core/Assert.h"

namespace kay::game
{

FixedStepClock::FixedStepClock(u32 maxStepsPerFrame) : m_maxStepsPerFrame(maxStepsPerFrame)
{
    KAY_ASSERT_MSG(maxStepsPerFrame > 0, "FixedStepClock: a frame must be able to run a step");
}

u32 FixedStepClock::advance(u64 frameNanoseconds, TimeControl& control)
{
    const u32 singleSteps = std::exchange(control.singleSteps, 0);
    u64 steps = singleSteps;
    if (!control.paused)
    {
        const f32 speed = std::clamp(control.speed, kMinTimeSpeed, kMaxTimeSpeed);
        // At normal speed the nanoseconds stay whole, as they came.
        m_left += speed == 1.0f
                      ? frameNanoseconds
                      : static_cast<u64>(static_cast<f64>(frameNanoseconds) * static_cast<f64>(speed));
        steps = m_left / kStepNanoseconds;
        m_left %= kStepNanoseconds;
    }
    if (steps > m_maxStepsPerFrame)
    {
        m_lost += (steps - m_maxStepsPerFrame) * kStepNanoseconds;
        steps = m_maxStepsPerFrame;
    }
    m_stepCount += steps;
    return static_cast<u32>(steps);
}

f32 FixedStepClock::alpha() const
{
    return static_cast<f32>(static_cast<f64>(m_left) / static_cast<f64>(kStepNanoseconds));
}

} // namespace kay::game
