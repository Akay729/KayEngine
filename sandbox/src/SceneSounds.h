// SPDX-License-Identifier: MIT
#pragma once

// What makes a sound of its own in the scenes of the sandbox: the fan of the laptop in the room, the vents
// and the tanks of the generated level. Compiled into the tests too (tests/sandbox/).

#include "kay/audio/SoundPlayer.h"
#include "kay/core/Types.h"
#include "kay/scene/World.h"

namespace kay::sandbox
{

// Gives a game::SoundEmitter to the meshes whose name says what they are, in the middle of each: returns how
// many. Those whose event `player` does not have stay silent.
u32 addSceneSounds(scene::World& world, audio::SoundPlayer& player);

} // namespace kay::sandbox
