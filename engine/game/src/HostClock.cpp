// SPDX-License-Identifier: MIT
#include "kay/game/HostClock.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kay::game
{

namespace
{

constexpr f64 kNever = -std::numeric_limits<f64>::infinity();
// When it must go elsewhere it goes slower or faster by this much at most: nobody notices.
constexpr f64 kMaxRate = 0.1;
// Farther than this it jumps there.
constexpr f64 kMaxDistance = 60.0;

} // namespace

f64 HostClock::wanted() const
{
    const f64 latest = *std::ranges::max_element(m_latest);
    // Even if the next state is lost, there is the one after it.
    return static_cast<f64>(m_step) - latest - 2.0 * static_cast<f64>(m_between);
}

void HostClock::arrived(u32 moment)
{
    const f64 behind = static_cast<f64>(m_step) - static_cast<f64>(moment);
    m_newest = m_running ? std::max(m_newest, moment) : moment;
    if (!m_running)
    {
        m_latest.fill(kNever);
        m_latest[m_window] = behind;
        m_shown = wanted();
        m_running = true;
        return;
    }
    m_latest[m_window] = std::max(m_latest[m_window], behind);
}

void HostClock::step()
{
    m_step += 1;
    if (!m_running)
    {
        return;
    }
    if (++m_inWindow == kWindowSteps && std::isfinite(m_latest[m_window]))
    {
        m_inWindow = 0;
        m_window = (m_window + 1) % kWindows;
        m_latest[m_window] = kNever;
    }
    m_inWindow = std::min(m_inWindow, kWindowSteps - 1);
    // The next window may still be empty: the others count.
    const f64 distance = wanted() - (m_shown + 1.0);
    if (!std::isfinite(distance))
    {
        m_shown += 1.0;
        return;
    }
    m_shown += std::abs(distance) > kMaxDistance ? 1.0 + distance
                                                 : 1.0 + std::clamp(distance * 0.05, -kMaxRate, kMaxRate);
}

} // namespace kay::game
