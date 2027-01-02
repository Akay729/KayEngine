// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{

// Where a camera is, and where it looks, as scene::Camera: the angles in radians.
struct CameraPose
{
    math::Vec3 position{0.0f};
    f32 yaw = 0.0f;
    f32 pitch = 0.0f;
};

struct CameraPathPoint
{
    f32 seconds = 0.0f; // from the start of the path
    math::Vec3 position{0.0f};
    f32 yaw = 0.0f; // in degrees, as --camera takes them
    f32 pitch = 0.0f;
};

// The way of a camera through a scene, to draw the same frames again on every machine: for measuring and for
// comparing images. It is a JSON file that the sandbox records (--record-path) and plays (--camera-path).
struct CameraPath
{
    // The sandbox plays a path at this rate, whatever the time a frame takes: frame n is at n / kFrameRate.
    static constexpr u32 kFrameRate = 60;

    std::vector<CameraPathPoint> points; // in the order of their time, from 0

    // Where the camera is after `seconds`: on a smooth curve through the points; at the first before the
    // start and at the last after the end.
    [[nodiscard]] CameraPose at(f64 seconds) const;
    [[nodiscard]] f64 seconds() const;
    // How many frames it takes to play it, both ends included.
    [[nodiscard]] u32 frames() const;
};

// Reads and writes the file of a path. nullopt or false (logged) when it cannot, and for a path without
// points, or with points out of order.
[[nodiscard]] std::optional<CameraPath> loadCameraPath(const std::filesystem::path& file);
[[nodiscard]] bool saveCameraPath(const std::filesystem::path& file, const CameraPath& path);

// Makes a path out of a camera that somebody moves.
class CameraRecorder
{
public:
    // A point every quarter of a second: the curve between them follows a camera moved by hand.
    static constexpr f64 kInterval = 0.25;

    // Once per frame, with the time since the frame before. The path starts when the camera first moves.
    void update(const CameraPose& pose, f64 seconds);
    // What has been recorded, without the time in which the camera stood still at the end.
    [[nodiscard]] CameraPath path() const;

private:
    CameraPath m_path;
    std::optional<CameraPose> m_start; // until the camera moves
    f64 m_seconds = 0.0;
    f64 m_nextPoint = 0.0;
};

KAY_DESCRIBED(CameraPathPoint);
KAY_DESCRIBED(CameraPath);

} // namespace kay::sandbox
