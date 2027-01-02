// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "kay/core/Types.h"

namespace kay::game
{

// Which moment of the host's game a guest shows. What the host says arrives some time after, now sooner and
// now later: what moves is shown as it was a little before, so that there is always a state after it to go
// to. That little is as short as the network lets it be, and grows when it is irregular.
//
// Moments are steps of the game (FixedStepClock), of the host.
class HostClock
{
public:
    // The states leave every `stepsBetweenStates` steps of the host.
    explicit HostClock(u32 stepsBetweenStates = 2) : m_between(stepsBetweenStates) {}

    // A state has arrived that is of that moment.
    void arrived(u32 moment);
    // At each step of this computer.
    void step();

    [[nodiscard]] bool isRunning() const { return m_running; }
    // To be shown now.
    [[nodiscard]] f64 shown() const { return m_shown; }
    // How many steps that is before the last state that has arrived, on average.
    [[nodiscard]] f64 delaySteps() const { return static_cast<f64>(m_newest) - m_shown; }

private:
    static constexpr u32 kWindows = 4;
    static constexpr u32 kWindowSteps = 30;

    [[nodiscard]] f64 wanted() const;

    u32 m_between;
    u32 m_step = 0;   // of this computer
    u32 m_newest = 0; // moment that has arrived
    f64 m_shown = 0.0;
    bool m_running = false;
    // By how much the states have been behind m_step at most, in each of the last windows of time.
    std::array<f64, kWindows> m_latest{};
    u32 m_window = 0;
    u32 m_inWindow = 0;
};

} // namespace kay::game
