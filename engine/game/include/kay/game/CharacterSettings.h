// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterCameras.h"

namespace kay::game
{

// What can be changed of who the player moves, while the game runs (registerCVars in GameCVars.h).
struct CharacterSettings
{
    CharacterMovement movement;
    // Vertical, in degrees, in first and in third person: the player's choice. A wide one makes fewer people
    // sick.
    f32 fieldOfView = 60.0f;
    ThirdPersonView thirdPerson;
};
inline constexpr f32 kMinFieldOfView = 40.0f;
inline constexpr f32 kMaxFieldOfView = 100.0f;
inline constexpr f32 kMinCharacterSpeed = 0.5f;
inline constexpr f32 kMaxCharacterSpeed = 20.0f;
inline constexpr f32 kMaxJumpHeight = 5.0f;
inline constexpr f32 kMinCameraDistance = 0.5f;
inline constexpr f32 kMaxCameraDistance = 8.0f;
inline constexpr f32 kMaxCameraHeight = 2.0f;

} // namespace kay::game
