// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"

namespace kay::game
{

// The game advances in steps of this length, whatever the frame rate: the same inputs give the same game on
// every machine, and the physics never sees a step so long that things go through each other.
inline constexpr u32 kStepsPerSecond = 60;
inline constexpr f32 kStepSeconds = 1.0f / static_cast<f32>(kStepsPerSecond);
// The clock counts whole nanoseconds: a step is 1/60 s to 0.02 parts in a million.
inline constexpr u64 kStepNanoseconds = 16'666'667;

// A frame runs this many steps at most: below 15 frames per second the game slows down.
inline constexpr u32 kMaxStepsPerFrame = 4;

// The range of TimeControl::speed. At 2 a game at 30 frames per second still fits kMaxStepsPerFrame.
inline constexpr f32 kMinTimeSpeed = 0.05f;
inline constexpr f32 kMaxTimeSpeed = 2.0f;

// How the time of the game passes, for debugging: the program changes it between two frames.
struct TimeControl
{
    bool paused = false;
    f32 speed = 1.0f;    // of the real time, from kMinTimeSpeed to kMaxTimeSpeed
    u32 singleSteps = 0; // to run in the next frame although it is paused; the clock takes them back to 0
};

// Turns the time of the frames, whatever it is, into a whole number of steps. What is left over waits for the
// next frame, and says how far between the last two steps the frame is to be drawn (alpha).
//
//     game::FixedStepClock clock;
//     // every frame:
//     for (u32 step = clock.advance(frameNanoseconds, timeControl); step > 0; --step)
//     {
//         game::beginStep(world);
//         ... // the systems, each for kStepSeconds
//     }
//     game::interpolateMotion(world, clock.alpha());
//
// What is drawn is thus up to a step behind the game: the price of a movement that is smooth at every frame
// rate.
class FixedStepClock
{
public:
    explicit FixedStepClock(u32 maxStepsPerFrame = kMaxStepsPerFrame);

    // The steps to run in this frame, which comes `frameNanoseconds` after the one before. When they would be
    // more than the most allowed, the time of the others is lost: catching up would make the next frame even
    // longer. While paused only the single steps asked for run, and alpha stays as it is.
    [[nodiscard]] u32 advance(u64 frameNanoseconds, TimeControl& control);

    // From 0, the state before the last step, to 1 excluded, the state after it.
    [[nodiscard]] f32 alpha() const;
    // Since the clock was made: the time of the game is this many steps.
    [[nodiscard]] u64 stepCount() const { return m_stepCount; }
    // The time given up because frames were too long: above 0, the game has run slower than it should.
    [[nodiscard]] u64 lostNanoseconds() const { return m_lost; }

private:
    u64 m_left = 0; // nanoseconds not yet in a step, less than one step
    u64 m_stepCount = 0;
    u64 m_lost = 0;
    u32 m_maxStepsPerFrame = 0;
};

} // namespace kay::game
