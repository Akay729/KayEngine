// SPDX-License-Identifier: MIT
// The dead zone and the curve of the sticks.
#include <initializer_list>

#include <doctest/doctest.h>

#include "kay/game/InputSettings.h"
#include "kay/math/Math.h"

using doctest::Approx;
using kay::f32;
using kay::game::withCurve;
using kay::game::withoutDeadZone;
using kay::math::Vec2;

TEST_CASE("game::withoutDeadZone: nothing inside the zone, then from 0 to 1 in the same direction")
{
    constexpr f32 kZone = 0.2f;
    CHECK((withoutDeadZone(Vec2(0.0f), kZone) == Vec2(0.0f)));
    CHECK((withoutDeadZone(Vec2(0.0f), 0.0f) == Vec2(0.0f)));
    CHECK((withoutDeadZone(Vec2(0.14f, -0.14f), kZone) == Vec2(0.0f)));

    // No jump at the edge, whatever the direction.
    CHECK(glm::length(withoutDeadZone(Vec2(0.201f, 0.0f), kZone)) < 0.01f);
    // Halfway between the two zones.
    const f32 middle = (kZone + 1.0f - kay::game::kStickOuterZone) / 2.0f;
    CHECK(withoutDeadZone(Vec2(0.0f, middle), kZone).y == Approx(0.5f));
    CHECK(withoutDeadZone(Vec2(0.0f, 1.0f), kZone).y == 1.0f);

    // A small push on the side of one that is almost all the way: a zone for each axis would lose it.
    const Vec2 pushed(0.9f, 0.1f);
    const Vec2 left = withoutDeadZone(pushed, kZone);
    CHECK(left.y > 0.05f);
    CHECK(left.y / left.x == Approx(pushed.y / pushed.x));

    // Some sticks reach the corners.
    CHECK(glm::length(withoutDeadZone(Vec2(-1.0f, 1.0f), kZone)) == Approx(1.0f));

    // The longest zone leaves some way, and one that makes no sense is brought back.
    CHECK(withoutDeadZone(Vec2(0.8f, 0.0f), kay::game::kMaxStickDeadZone).x > 0.5f);
    CHECK(withoutDeadZone(Vec2(1.0f, 0.0f), 3.0f).x == 1.0f);
}

TEST_CASE("game::withCurve: slower at first, and the same at the ends and in the direction")
{
    CHECK((withCurve(Vec2(0.0f), 2.0f) == Vec2(0.0f)));
    CHECK(withCurve(Vec2(-1.0f, 0.0f), 2.0f).x == Approx(-1.0f));
    CHECK(withCurve(Vec2(0.5f, 0.0f), 2.0f).x == Approx(0.25f));
    CHECK(withCurve(Vec2(0.5f, 0.0f), 1.0f).x == Approx(0.5f));
    const Vec2 curved = withCurve(Vec2(0.3f, -0.4f), 3.0f);
    CHECK(glm::length(curved) == Approx(0.125f));
    CHECK(curved.y / curved.x == Approx(-4.0f / 3.0f));
}
