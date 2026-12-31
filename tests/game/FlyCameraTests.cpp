// SPDX-License-Identifier: MIT
// The flying camera: how it turns and moves, the same at every frame rate, and with the program that moves it
// too.
#include <algorithm>
#include <cmath>
#include <initializer_list>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/FlyCamera.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::game::FlyCamera;
using kay::game::FlyCameraInput;
using kay::game::kStepNanoseconds;
using kay::math::Vec3;
using kay::scene::Camera;

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CAPTURE(actual.x);
    CAPTURE(actual.y);
    CAPTURE(actual.z);
    CHECK(glm::distance(actual, expected) < 1e-4f);
}

// Half a second of flight in frames of a step: the last one is drawn as it was a step before, so one more
// shows where it has arrived.
void flyHalfASecond(FlyCamera& fly, Camera& camera, FlyCameraInput input)
{
    for (int frame = 0; frame < 30; ++frame)
    {
        fly.update(camera, input, kStepNanoseconds);
    }
    input.move = Vec3(0.0f);
    fly.update(camera, input, kStepNanoseconds);
}

} // namespace

TEST_CASE("game::FlyCamera: moving forward follows the view direction")
{
    FlyCamera fly;
    Camera camera;
    camera.yaw = kay::math::radians(-90.0f); // looking along +X
    camera.pitch = kay::math::radians(30.0f);
    FlyCameraInput input;
    input.move = Vec3(0.0f, 0.0f, 1.0f);
    input.speed = 2.0f;
    flyHalfASecond(fly, camera, input);
    // One meter along the view direction, upwards too.
    checkNear(camera.position, Vec3(std::sqrt(3.0f) * 0.5f, 0.5f, 0.0f));

    SUBCASE("sideways and up stay horizontal and vertical")
    {
        const Vec3 start = camera.position;
        input.move = Vec3(1.0f, 0.0f, 0.0f);
        flyHalfASecond(fly, camera, input);
        checkNear(camera.position - start, Vec3(0.0f, 0.0f, 1.0f)); // the right of +X is +Z
        input.move = Vec3(0.0f, -1.0f, 0.0f);
        flyHalfASecond(fly, camera, input);
        checkNear(camera.position - start, Vec3(0.0f, -1.0f, 1.0f));
    }
    SUBCASE("diagonals are not faster")
    {
        const Vec3 start = camera.position;
        input.move = Vec3(1.0f, 0.0f, 1.0f);
        flyHalfASecond(fly, camera, input);
        CHECK(glm::length(camera.position - start) == doctest::Approx(1.0f));
    }
}

TEST_CASE("game::FlyCamera: it turns at once, the pitch stops at 89 degrees and the yaw wraps around")
{
    FlyCamera fly;
    Camera camera;
    FlyCameraInput input;
    input.pitchDelta = 3.0f;
    fly.update(camera, input, 0); // without waiting for a step
    CHECK(camera.pitch == doctest::Approx(kay::scene::kMaxPitch));
    CHECK(kay::math::degrees(camera.pitch) == doctest::Approx(89.0f));
    input.pitchDelta = -10.0f;
    fly.update(camera, input, 0);
    CHECK(camera.pitch == doctest::Approx(-kay::scene::kMaxPitch));

    input.pitchDelta = 0.0f;
    input.yawDelta = 1.0f;
    for (int turn = 0; turn < 100; ++turn)
    {
        fly.update(camera, input, 0);
        CHECK(std::abs(camera.yaw) <= kay::math::kPi);
    }
    // 100 radians are 15 full turns plus 5.75 radians, that is -0.53 radians.
    CHECK(camera.yaw == doctest::Approx(std::remainder(100.0f, 2.0f * kay::math::kPi)).epsilon(1e-4));
}

TEST_CASE("game::FlyCamera: the same flight at every frame rate")
{
    const Vec3 start(1.0f, 1.7f, 3.0f);
    const auto positionAfterASecond = [&start](u32 framesPerSecond)
    {
        FlyCamera fly;
        Camera camera;
        camera.position = start;
        FlyCameraInput input;
        input.move = Vec3(0.0f, 0.0f, 1.0f);
        const u64 second = 1'000'000'000ull;
        f32 longest = 0.0f;
        for (u64 frame = 0; frame < framesPerSecond; ++frame)
        {
            const Vec3 before = camera.position;
            fly.update(camera, input,
                       second * (frame + 1) / framesPerSecond - second * frame / framesPerSecond);
            longest = std::max(longest, glm::distance(camera.position, before));
        }
        // It goes on smoothly: no frame moves it by more than its share of the way.
        CHECK(longest <= doctest::Approx(input.speed / static_cast<f32>(framesPerSecond)).epsilon(0.01));
        return camera.position;
    };
    // 3 meters a second, drawn a step behind.
    const Vec3 expected = start - Vec3(0.0f, 0.0f, 3.0f * (1.0f - kay::game::kStepSeconds));
    for (const u32 framesPerSecond : {10u, 30u, 60u, 75u, 144u, 1000u})
    {
        CAPTURE(framesPerSecond);
        checkNear(positionAfterASecond(framesPerSecond), expected);
    }
    // After a stall it does not jump away: a tenth of a second at most.
    FlyCamera fly;
    Camera camera;
    FlyCameraInput input;
    input.move = Vec3(0.0f, 0.0f, 1.0f);
    fly.update(camera, input, 5'000'000'000ull);
    CHECK(glm::length(camera.position) <= 0.3f);
}

TEST_CASE("game::FlyCamera: the program can move the camera too")
{
    FlyCamera fly;
    Camera camera;
    FlyCameraInput input;
    // One that stands still is exactly where the program puts it, frame after frame.
    const Vec3 place(0.1f, 1.7f, -3.3f);
    camera.position = place;
    Vec3 expected = place;
    for (int frame = 0; frame < 100; ++frame)
    {
        fly.update(camera, input, kStepNanoseconds / 3);
        CHECK(camera.position == expected);
        camera.position += Vec3(0.01f, 0.0f, 0.003f);
        expected += Vec3(0.01f, 0.0f, 0.003f);
    }
    // In flight the two movements add up.
    camera.position = Vec3(0.0f);
    input.move = Vec3(1.0f, 0.0f, 0.0f);
    for (int frame = 0; frame < 90; ++frame)
    {
        fly.update(camera, input, kStepNanoseconds / 3 + 1);
        camera.position.y += 0.01f;
    }
    input.move = Vec3(0.0f);
    fly.update(camera, input, 2 * kStepNanoseconds);
    checkNear(camera.position, Vec3(1.5f, 0.9f, 0.0f));
}
