// SPDX-License-Identifier: MIT
// The moment of the host's game that a guest shows: as late as the network asks for, and no more.
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/game/HostClock.h"

using namespace kay;
using kay::game::HostClock;

namespace
{

struct Seen
{
    f64 delay = 0.0;   // steps from the host's game to what is shown, at the end
    f64 fastest = 0.0; // how many steps the slowest and the fastest step of it were, after the first seconds
    f64 slowest = 10.0;
    u32 withoutNext = 0; // steps that showed a moment after the last state that had arrived
};

// `latency`, in steps, is that of each state, and 0 for one that is lost.
template <typename Latency>
Seen play(Latency&& latency, u32 steps = 3600)
{
    struct State
    {
        f64 arrival;
        u32 moment;
    };
    HostClock clock;
    std::vector<State> onTheWay;
    Seen seen;
    u32 newest = 0;
    f64 before = 0.0;
    for (u32 step = 100; step < 100 + steps; ++step)
    {
        if (step % 2 == 0)
        {
            if (const f64 after = latency(step); after > 0.0)
            {
                onTheWay.push_back({static_cast<f64>(step) + after, step});
            }
        }
        std::erase_if(onTheWay,
                      [&](const State& state)
                      {
                          const bool here = state.arrival <= static_cast<f64>(step);
                          if (here)
                          {
                              clock.arrived(state.moment);
                              newest = std::max(newest, state.moment);
                          }
                          return here;
                      });
        clock.step();
        if (step > 700)
        {
            seen.fastest = std::max(seen.fastest, clock.shown() - before);
            seen.slowest = std::min(seen.slowest, clock.shown() - before);
            seen.withoutNext += clock.shown() > static_cast<f64>(newest) ? 1u : 0u;
        }
        before = clock.shown();
        seen.delay = static_cast<f64>(step) - clock.shown();
    }
    return seen;
}

} // namespace

TEST_CASE("game::HostClock: on a regular network what is shown is two states old, and goes on evenly")
{
    CHECK_FALSE(HostClock().isRunning());
    const Seen near = play([](u32) { return 1.0; });
    CHECK(near.withoutNext == 0);
    CHECK(near.delay <= 7.0); // 0.1 seconds and a bit
    CHECK(near.fastest < 1.03);
    CHECK(near.slowest > 0.97);
    const Seen far = play([](u32) { return 9.0; });
    CHECK(far.withoutNext == 0);
    CHECK(far.delay == doctest::Approx(near.delay + 8.0).epsilon(0.02));
}

TEST_CASE("game::HostClock: when the states are late, or lost, it waits a little longer")
{
    std::mt19937 random(7);
    std::uniform_real_distribution<f64> part;
    const Seen regular = play([](u32) { return 4.0; });
    const Seen irregular = play([&](u32) { return 4.0 + 5.0 * part(random); });
    CHECK(irregular.delay > regular.delay + 2.0);
    CHECK(irregular.delay < regular.delay + 7.0);
    CHECK(irregular.withoutNext == 0);
    CHECK(irregular.fastest < 1.11);
    CHECK(irregular.slowest > 0.89);
    const Seen lossy = play([&](u32) { return part(random) < 0.05 ? 0.0 : 4.0; });
    CHECK(lossy.withoutNext < 30); // of 3000: only when two in a row are lost
}

TEST_CASE("game::HostClock: when the network changes it goes there slowly, and at once when it is far")
{
    const Seen worse = play([](u32 step) { return step < 1800 ? 3.0 : 9.0; });
    CHECK(worse.slowest > 0.89);
    CHECK(worse.delay == doctest::Approx(play([](u32) { return 9.0; }).delay).epsilon(0.03));
    const Seen better = play([](u32 step) { return step < 1800 ? 9.0 : 3.0; });
    CHECK(better.fastest < 1.11);
    CHECK(better.delay == doctest::Approx(play([](u32) { return 3.0; }).delay).epsilon(0.03));

    HostClock clock;
    clock.arrived(1000);
    clock.step();
    for (u32 i = 0; i < 400; ++i)
    {
        clock.arrived(90'000 + i); // another game
        clock.step();
    }
    CHECK(std::abs(clock.shown() - 90'396.0) < 5.0);
}
