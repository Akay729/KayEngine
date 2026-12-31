// SPDX-License-Identifier: MIT
// The clock that turns the time of the frames into fixed steps.
#include <initializer_list>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/game/FixedStepClock.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::game::FixedStepClock;
using kay::game::kStepNanoseconds;
using kay::game::TimeControl;

} // namespace

TEST_CASE("game::FixedStepClock: a sequence of frames gives the steps and what is left over")
{
    FixedStepClock clock;
    TimeControl control;
    CHECK(clock.alpha() == 0.0f);
    struct Frame
    {
        f32 length; // in steps
        u32 steps;
        f32 alpha;
    };
    for (const Frame& frame :
         {Frame{0.25f, 0, 0.25f}, Frame{0.5f, 0, 0.75f}, Frame{0.5f, 1, 0.25f}, Frame{1.0f, 1, 0.25f},
          Frame{2.5f, 2, 0.75f}, Frame{0.0f, 0, 0.75f}, Frame{3.5f, 4, 0.25f}, Frame{0.75f, 1, 0.0f}})
    {
        CAPTURE(frame.length);
        const auto nanoseconds =
            static_cast<u64>(static_cast<double>(frame.length) * static_cast<double>(kStepNanoseconds) + 0.5);
        CHECK(clock.advance(nanoseconds, control) == frame.steps);
        CHECK(clock.alpha() == doctest::Approx(frame.alpha).epsilon(1e-5));
    }
    CHECK(clock.stepCount() == 9);
    CHECK(clock.lostNanoseconds() == 0);
    // Frames as long as a step run one each, always: what is left over does not wander.
    for (int frame = 0; frame < 1000; ++frame)
    {
        CHECK(clock.advance(kStepNanoseconds, control) == 1);
    }
}

TEST_CASE("game::FixedStepClock: a second is the same number of steps at every frame rate")
{
    for (const u32 framesPerSecond : {20u, 30u, 59u, 60u, 75u, 144u, 240u, 1000u})
    {
        CAPTURE(framesPerSecond);
        FixedStepClock clock;
        TimeControl control;
        // Ten seconds, in frames of whole nanoseconds that add up to them.
        const u64 total = 10'000'000'000ull;
        const u64 frames = u64{framesPerSecond} * 10;
        for (u64 frame = 0; frame < frames; ++frame)
        {
            static_cast<void>(clock.advance(total * (frame + 1) / frames - total * frame / frames, control));
        }
        // The step is a hair longer than 1/60 s: the last one is about to come.
        CHECK(clock.stepCount() == 599);
        CHECK(clock.alpha() > 0.999f);
        CHECK(clock.lostNanoseconds() == 0);
    }
}

TEST_CASE("game::FixedStepClock: after the most steps of a frame the game slows down")
{
    FixedStepClock clock;
    TimeControl control;
    // Half a second: 30 steps, of which 4 run. The time of the others is lost, and the next frame is as any.
    CHECK(clock.advance(30 * kStepNanoseconds + kStepNanoseconds / 2, control) == 4);
    CHECK(clock.lostNanoseconds() == 26 * kStepNanoseconds);
    CHECK(clock.alpha() == doctest::Approx(0.5f));
    CHECK(clock.advance(kStepNanoseconds, control) == 1);
    CHECK(clock.stepCount() == 5);

    FixedStepClock patient(10);
    CHECK(patient.advance(9 * kStepNanoseconds, control) == 9);
}

TEST_CASE("game::FixedStepClock: a paused game stands still, or goes on one step at a time")
{
    FixedStepClock clock;
    TimeControl control;
    CHECK(clock.advance(kStepNanoseconds + kStepNanoseconds / 4, control) == 1);
    control.paused = true;
    CHECK(clock.advance(100 * kStepNanoseconds, control) == 0);
    CHECK(clock.alpha() == doctest::Approx(0.25f));
    CHECK(clock.lostNanoseconds() == 0); // the pause is not a frame too long

    control.singleSteps = 1;
    CHECK(clock.advance(kStepNanoseconds / 2, control) == 1);
    CHECK(control.singleSteps == 0);
    CHECK(clock.alpha() == doctest::Approx(0.25f)); // the image goes on by a whole step
    CHECK(clock.advance(kStepNanoseconds / 2, control) == 0);

    // It resumes from where it was, without the time of the pause. A step asked for too late is forgotten.
    control.paused = false;
    control.singleSteps = 1;
    CHECK(clock.advance(kStepNanoseconds / 4, control) == 0);
    CHECK(control.singleSteps == 0);
    CHECK(clock.alpha() == doctest::Approx(0.5f));
}

TEST_CASE("game::FixedStepClock: the speed of the time, within its limits")
{
    const auto stepsIn = [](f32 speed, u32 frames)
    {
        FixedStepClock clock;
        TimeControl control;
        control.speed = speed;
        for (u32 frame = 0; frame < frames; ++frame)
        {
            static_cast<void>(clock.advance(kStepNanoseconds, control));
        }
        return clock.stepCount();
    };
    CHECK(stepsIn(1.0f, 100) == 100);
    CHECK(stepsIn(0.5f, 101) == 50);
    CHECK(stepsIn(2.0f, 100) == 200);
    CHECK(stepsIn(50.0f, 100) == stepsIn(kay::game::kMaxTimeSpeed, 100));
    CHECK(stepsIn(-1.0f, 100) == stepsIn(kay::game::kMinTimeSpeed, 100));
}
