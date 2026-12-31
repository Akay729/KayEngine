// SPDX-License-Identifier: MIT
#include "kay/game/GameCVars.h"

#include <span>
#include <string>

namespace kay::game
{

void registerCVars(CVarRegistry& registry, TimeControl& time)
{
    registry.addBool(
        {"game.paused", "Stops the time of the game; the camera goes on flying", CVarFlags::Development},
        time.paused);
    registry.addReal(
        {"game.speed", "How fast the time of the game passes: 1 is the real time", CVarFlags::Development},
        time.speed, kMinTimeSpeed, kMaxTimeSpeed);
    registry.addCommand({"game.step", "Pauses the game and runs one step of it", CVarFlags::Development}, "",
                        [&time](std::span<const std::string> arguments)
                        {
                            if (!arguments.empty())
                            {
                                return CVarReply{false, "usage: game.step"};
                            }
                            time.paused = true;
                            ++time.singleSteps;
                            return CVarReply{true, {}};
                        });
}

} // namespace kay::game
