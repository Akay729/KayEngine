// SPDX-License-Identifier: MIT
#include "kay/game/InputSettings.h"

#include <algorithm>
#include <cmath>

namespace kay::game
{

math::Vec2 withoutDeadZone(const math::Vec2& stick, f32 deadZone)
{
    const f32 length = glm::length(stick);
    const f32 inner = std::clamp(deadZone, 0.0f, kMaxStickDeadZone);
    if (length <= inner || length == 0.0f)
    {
        return math::Vec2(0.0f);
    }
    const f32 deflection = std::min((length - inner) / (1.0f - kStickOuterZone - inner), 1.0f);
    return stick * (deflection / length);
}

math::Vec2 withCurve(const math::Vec2& deflection, f32 curve)
{
    const f32 length = glm::length(deflection);
    return length > 0.0f ? deflection * (std::pow(length, curve) / length) : deflection;
}

} // namespace kay::game
