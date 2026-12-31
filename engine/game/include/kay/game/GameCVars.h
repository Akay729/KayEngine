// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/CVar.h"
#include "kay/game/FixedStepClock.h"

namespace kay::game
{

// Registers the variables game.paused and game.speed, which are `time`, and the command game.step, which
// pauses the game and runs one step. They are for who makes the game (CVarFlags::Development), and are not
// remembered from a run to the next. `time` must outlive the registry.
void registerCVars(CVarRegistry& registry, TimeControl& time);

} // namespace kay::game
