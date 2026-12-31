// SPDX-License-Identifier: MIT
// The camera: directions from yaw and pitch, its view matrix and its exposure value.
#include <cmath>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"

namespace
{

using kay::f32;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::scene::Camera;

void checkNear(const Vec3& actual, const Vec3& expected)
{
    CAPTURE(actual.x);
    CAPTURE(actual.y);
    CAPTURE(actual.z);
    CHECK(actual.x == doctest::Approx(expected.x).epsilon(1e-5));
    CHECK(actual.y == doctest::Approx(expected.y).epsilon(1e-5));
    CHECK(actual.z == doctest::Approx(expected.z).epsilon(1e-5));
}

} // namespace

TEST_CASE("scene::Camera: yaw and pitch give the expected direction")
{
    Camera camera;
    SUBCASE("yaw 0 and pitch 0 look along -Z, with +X to the right")
    {
        checkNear(camera.forward(), Vec3(0.0f, 0.0f, -1.0f));
        checkNear(camera.right(), Vec3(1.0f, 0.0f, 0.0f));
    }
    SUBCASE("positive yaw turns left")
    {
        camera.yaw = kay::math::radians(90.0f);
        checkNear(camera.forward(), Vec3(-1.0f, 0.0f, 0.0f));
        checkNear(camera.right(), Vec3(0.0f, 0.0f, -1.0f));
    }
    SUBCASE("positive pitch looks up")
    {
        camera.pitch = kay::math::radians(30.0f);
        checkNear(camera.forward(), Vec3(0.0f, 0.5f, -std::sqrt(3.0f) * 0.5f));
        checkNear(camera.right(), Vec3(1.0f, 0.0f, 0.0f));
    }
    SUBCASE("lookAt turns towards a point")
    {
        camera.position = Vec3(1.6f, 1.3f, 2.4f);
        camera.lookAt(Vec3(0.0f, 0.0f, 0.0f));
        checkNear(camera.forward(), glm::normalize(-camera.position));
    }
}

TEST_CASE("scene::Camera: the view matrix puts what the camera sees on -Z")
{
    Camera camera;
    camera.position = Vec3(2.0f, 1.0f, -3.0f);
    camera.yaw = kay::math::radians(40.0f);
    camera.pitch = kay::math::radians(-20.0f);
    const Vec4 seen = camera.viewMatrix() * Vec4(camera.position + camera.forward() * 5.0f, 1.0f);
    checkNear(Vec3(seen), Vec3(0.0f, 0.0f, -5.0f));
    // And the projection gives it a depth between 0 and 1.
    const Vec4 clip = camera.projectionMatrix(16.0f / 9.0f) * seen;
    CHECK(clip.z / clip.w > 0.0f);
    CHECK(clip.z / clip.w < 1.0f);
}

TEST_CASE("scene::Camera: aperture, shutter time and ISO give the exposure value")
{
    Camera camera;
    camera.iso = 100.0f;
    // The definition of EV 0: f/1 for a second.
    camera.aperture = 1.0f;
    camera.shutterTime = 1.0f;
    CHECK(camera.ev100() == doctest::Approx(0.0f));
    // The "sunny 16" rule of photographers: in full sun, f/16 and the inverse of the ISO, EV 15.
    camera.aperture = 16.0f;
    camera.shutterTime = 1.0f / 125.0f;
    CHECK(camera.ev100() == doctest::Approx(14.97f).epsilon(0.001));
    // Each of these halves the light that the image records, or doubles it: one EV.
    const f32 sunny = camera.ev100();
    camera.shutterTime *= 0.5f;
    CHECK(camera.ev100() == doctest::Approx(sunny + 1.0f));
    camera.iso *= 2.0f;
    CHECK(camera.ev100() == doctest::Approx(sunny));
    camera.aperture *= std::sqrt(0.5f);
    CHECK(camera.ev100() == doctest::Approx(sunny - 1.0f));

    // The defaults are for a room lit by its lamps.
    CHECK(Camera{}.ev100() == doctest::Approx(5.878f).epsilon(0.001));
}
