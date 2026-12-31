// SPDX-License-Identifier: MIT
// The variables and the command that stop and slow down the time of the game.
#include <doctest/doctest.h>

#include "kay/core/CVar.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/GameCVars.h"

TEST_CASE("game::registerCVars: the pause, the speed and the single step by name")
{
    kay::game::TimeControl time;
    kay::CVarRegistry registry;
    kay::game::registerCVars(registry, time);

    CHECK(registry.setFromText("game.paused", "on").succeeded);
    CHECK(time.paused);
    CHECK(registry.setFromText("game.paused", "off").succeeded);
    CHECK_FALSE(time.paused);
    CHECK(registry.setFromText("game.speed", "0.25").succeeded);
    CHECK(time.speed == 0.25f);
    static_cast<void>(registry.setFromText("game.speed", "100"));
    CHECK(time.speed <= kay::game::kMaxTimeSpeed);

    // A step at a time, from a game that was running.
    CHECK(registry.execute("game.step").succeeded);
    CHECK(registry.execute("game.step").succeeded);
    CHECK(time.paused);
    CHECK(time.singleSteps == 2);
    CHECK_FALSE(registry.execute("game.step 3").succeeded);
    CHECK(time.singleSteps == 2);

    // Nobody who plays finds them, nor are they remembered.
    kay::CVarRegistry released(false);
    kay::game::registerCVars(released, time);
    CHECK(released.find("game.paused") == nullptr);
    for (const kay::CVar& variable : registry.variables())
    {
        CHECK_FALSE(kay::hasFlag(variable.flags(), kay::CVarFlags::Saved));
    }
}
