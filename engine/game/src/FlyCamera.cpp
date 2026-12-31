// SPDX-License-Identifier: MIT
#include "kay/game/FlyCamera.h"

#include <algorithm>
#include <cmath>

namespace kay::game
{

void FlyCamera::update(scene::Camera& camera, const FlyCameraInput& input, u64 frameNanoseconds)
{
    camera.yaw = std::remainder(camera.yaw + input.yawDelta, 2.0f * math::kPi);
    camera.pitch = std::clamp(camera.pitch + input.pitchDelta, -scene::kMaxPitch, scene::kMaxPitch);

    if (camera.position != m_drawn)
    {
        // The program has moved it. A camera that was still is exactly where the program has put it; one in
        // flight keeps the part of the step that it has yet to show.
        const math::Vec3 rest = m_current - m_drawn;
        const math::Vec3 done = m_previous - m_drawn;
        m_current = camera.position + rest;
        m_previous = camera.position + done;
    }

    math::Vec3 move = input.move;
    const f32 length = glm::length(move);
    if (length > 1.0f)
    {
        move /= length;
    }
    const math::Vec3 up(0.0f, 1.0f, 0.0f);
    const math::Vec3 velocity =
        (camera.right() * move.x + up * move.y + camera.forward() * move.z) * input.speed;
    TimeControl realTime;
    for (u32 step = m_clock.advance(frameNanoseconds, realTime); step > 0; --step)
    {
        m_previous = m_current;
        m_current += velocity * kStepSeconds;
    }
    m_drawn = m_previous + (m_current - m_previous) * m_clock.alpha();
    camera.position = m_drawn;
}

} // namespace kay::game
