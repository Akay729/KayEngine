// SPDX-License-Identifier: MIT
#include "kay/scene/Camera.h"

#include <algorithm>
#include <cmath>

#include "kay/core/Assert.h"

namespace kay::scene
{

namespace
{

constexpr math::Vec3 kWorldUp{0.0f, 1.0f, 0.0f};

} // namespace

math::Vec3 Camera::forward() const
{
    const f32 horizontal = std::cos(pitch);
    return {-std::sin(yaw) * horizontal, std::sin(pitch), -std::cos(yaw) * horizontal};
}

math::Vec3 Camera::right() const
{
    return {std::cos(yaw), 0.0f, -std::sin(yaw)};
}

void Camera::lookAt(const math::Vec3& target)
{
    const math::Vec3 direction = target - position;
    const f32 distance = glm::length(direction);
    if (distance <= 0.0f)
    {
        return;
    }
    // The inverse of forward(): pitch from the height, yaw from the horizontal part.
    pitch = std::clamp(std::asin(std::clamp(direction.y / distance, -1.0f, 1.0f)), -kMaxPitch, kMaxPitch);
    if (direction.x != 0.0f || direction.z != 0.0f)
    {
        yaw = std::atan2(-direction.x, -direction.z);
    }
}

math::Mat4 Camera::viewMatrix() const
{
    return math::lookAt(position, position + forward(), kWorldUp);
}

math::Mat4 Camera::projectionMatrix(f32 aspect) const
{
    return math::perspectiveReverseZ(verticalFov, aspect, nearPlane);
}

f32 Camera::ev100() const
{
    KAY_ASSERT_MSG(aperture > 0.0f && shutterTime > 0.0f && iso > 0.0f,
                   "Camera: aperture, shutter time and ISO must be above 0");
    return std::log2(aperture * aperture / shutterTime * (100.0f / iso));
}

void applyFlyInput(Camera& camera, const FlyCameraInput& input, f32 deltaSeconds)
{
    camera.yaw = std::remainder(camera.yaw + input.yawDelta, 2.0f * math::kPi);
    camera.pitch = std::clamp(camera.pitch + input.pitchDelta, -kMaxPitch, kMaxPitch);

    math::Vec3 move = input.move;
    const f32 length = glm::length(move);
    if (length > 1.0f)
    {
        move /= length;
    }
    const math::Vec3 velocity = camera.right() * move.x + kWorldUp * move.y + camera.forward() * move.z;
    camera.position += velocity * (input.speed * deltaSeconds);
}

} // namespace kay::scene
