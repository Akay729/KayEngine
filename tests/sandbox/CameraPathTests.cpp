// SPDX-License-Identifier: MIT
// The paths of the camera (kay::sandbox::CameraPath): the same place at the same time, every time.
#include <cmath>
#include <filesystem>
#include <optional>

#include <doctest/doctest.h>

#include "CameraPath.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace
{

using doctest::Approx;
using kay::f32;
using kay::f64;
using kay::u32;
using kay::math::Vec3;
using kay::sandbox::CameraPath;
using kay::sandbox::CameraPathPoint;
using kay::sandbox::CameraPose;
using kay::sandbox::CameraRecorder;

[[nodiscard]] CameraPathPoint makePoint(f32 seconds, Vec3 position, f32 yaw, f32 pitch = 0.0f)
{
    CameraPathPoint point;
    point.seconds = seconds;
    point.position = position;
    point.yaw = yaw;
    point.pitch = pitch;
    return point;
}

[[nodiscard]] CameraPath makePath()
{
    CameraPath path;
    path.points = {makePoint(0.0f, {0.0f, 1.6f, 0.0f}, 170.0f),
                   makePoint(1.0f, {1.0f, 1.6f, 0.0f}, -170.0f, 10.0f),
                   makePoint(3.0f, {1.0f, 1.6f, 4.0f}, -90.0f, 0.0f)};
    return path;
}

} // namespace

TEST_CASE("sandbox::CameraPath: it passes through its points and stops at the ends")
{
    const CameraPath path = makePath();
    CHECK(path.seconds() == 3.0);
    CHECK(path.frames() == 181u);
    for (const CameraPathPoint& point : path.points)
    {
        const CameraPose pose = path.at(static_cast<f64>(point.seconds));
        CAPTURE(point.seconds);
        CHECK(pose.position.x == Approx(point.position.x));
        CHECK(pose.position.z == Approx(point.position.z));
        CHECK(pose.pitch == Approx(kay::math::radians(point.pitch)));
        CHECK(std::cos(pose.yaw) == Approx(std::cos(kay::math::radians(point.yaw))));
        CHECK(std::sin(pose.yaw) == Approx(std::sin(kay::math::radians(point.yaw))));
    }
    CHECK(path.at(-1.0).position == path.at(0.0).position);
    CHECK(path.at(9.0).position == path.at(3.0).position);

    // From 170 to -170 degrees it turns by 20, not by 340.
    const f32 middle = kay::math::degrees(path.at(0.5).yaw);
    CHECK(middle > 170.0f);
    CHECK(middle < 192.0f);
}

TEST_CASE("sandbox::CameraPath: playing it twice gives the same poses, from its file too")
{
    const kay::tests::ScratchDirectory folder("camera-path");
    const std::filesystem::path file = folder.path() / "path.json";
    const CameraPath path = makePath();
    REQUIRE(kay::sandbox::saveCameraPath(file, path));
    const std::optional<CameraPath> read = kay::sandbox::loadCameraPath(file);
    REQUIRE(read);
    REQUIRE(read->points.size() == path.points.size());
    u32 different = 0;
    for (u32 frame = 0; frame < path.frames(); ++frame)
    {
        const f64 seconds = static_cast<f64>(frame) / CameraPath::kFrameRate;
        const CameraPose a = path.at(seconds);
        const CameraPose b = read->at(seconds);
        different += a.position == b.position && a.yaw == b.yaw && a.pitch == b.pitch ? 0u : 1u;
    }
    CHECK(different == 0u);

    CameraPath wrong = path;
    wrong.points[2].seconds = 0.5f;
    REQUIRE(kay::sandbox::saveCameraPath(file, wrong));
    const kay::tests::ExpectedErrors expected;
    CHECK_FALSE(kay::sandbox::loadCameraPath(file).has_value());
    CHECK_FALSE(kay::sandbox::loadCameraPath(folder.path() / "missing.json").has_value());
    CHECK_FALSE(kay::sandbox::saveCameraPath(folder.path() / "empty.json", CameraPath{}));
}

TEST_CASE("sandbox::CameraPath: those of the performance tests can be played")
{
    for (const char* const name : {"room.json", "test.json"})
    {
        CAPTURE(name);
        const std::optional<CameraPath> path =
            kay::sandbox::loadCameraPath(std::filesystem::path(KAY_TEST_DATA_DIR) / "perf/paths" / name);
        REQUIRE(path);
        // Long enough for the slowest 1% to be more than one frame.
        CHECK(path->frames() > 300u);
    }
}

TEST_CASE("sandbox::CameraRecorder: a path as long as the movement of the camera")
{
    CameraRecorder recorder;
    CameraPose pose;
    constexpr f64 kFrame = 1.0 / 64.0;
    const auto hold = [&](u32 frames)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            recorder.update(pose, kFrame);
        }
    };
    hold(100); // still
    CHECK(recorder.path().points.empty());
    for (u32 i = 0; i < 128; ++i) // two seconds, two meters
    {
        pose.position.x += static_cast<f32>(kFrame);
        recorder.update(pose, kFrame);
    }
    hold(500);
    const CameraPath path = recorder.path();
    REQUIRE(path.points.size() >= 9);
    CHECK(path.points.front().seconds == 0.0f);
    CHECK(path.points.front().position.x == 0.0f);
    CHECK(path.points.back().position.x == 2.0f);
    CHECK(path.seconds() == Approx(2.0).epsilon(0.15));
    // Halfway it is where the camera was.
    CHECK(path.at(1.0).position.x == Approx(1.0).epsilon(0.02));
}
