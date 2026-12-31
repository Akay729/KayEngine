// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/CVar.h"
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"
#include "kay/game/CharacterSettings.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/InputSettings.h"

namespace kay::game
{

// Registers the variables game.paused and game.speed, which are `time`, and the command game.step, which
// pauses the game and runs one step. They are for who makes the game (CVarFlags::Development), and are not
// remembered from a run to the next. `time` must outlive the registry.
void registerCVars(CVarRegistry& registry, TimeControl& time);

// Registers the variables that are `settings`: input.mouseSensitivity, input.stickSensitivity,
// input.invertMouseY, input.invertStickY, input.stickDeadZone and input.stickCurve. They are the player's,
// and remembered (CVarFlags::Saved). `settings` must outlive the registry.
void registerCVars(CVarRegistry& registry, InputSettings& settings);

// Registers the variables that are `settings`: player.fieldOfView, player.cameraDistance and
// player.cameraHeight, which are the player's, and remembered (CVarFlags::Saved); player.walkSpeed,
// player.runSpeed, player.crouchSpeed and player.jumpHeight, which are for who makes the game
// (CVarFlags::Development). `settings` must outlive the registry.
void registerCVars(CVarRegistry& registry, CharacterSettings& settings);

// Registers the commands input.list, input.bind and input.reset, which show and change what moves the actions
// of `actions`, as `file` remembers it. Both must outlive the registry.
void registerCommands(CVarRegistry& registry, ActionMap& actions, BindingsFile& file);

} // namespace kay::game
