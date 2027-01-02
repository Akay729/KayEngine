// SPDX-License-Identifier: MIT
#include "CameraPath.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>

#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"
#include "kay/math/Reflection.h"

namespace kay::sandbox
{
namespace
{

using math::Vec3;

// A point of the Catmull-Rom curve between `b` and `c`, whose neighbors are `a` and `d`, at `t` from 0 to 1.
template <typename T>
[[nodiscard]] T curve(const T& a, const T& b, const T& c, const T& d, f32 t)
{
    const f32 t2 = t * t;
    const f32 t3 = t2 * t;
    return 0.5f * (2.0f * b + t * (c - a) + t2 * (2.0f * a - 5.0f * b + 4.0f * c - d) +
                   t3 * (3.0f * b - a - 3.0f * c + d));
}

// `angle` plus the whole turns that bring it nearest to `reference`, in degrees: the camera turns the short
// way.
[[nodiscard]] f32 nearestTurn(f32 angle, f32 reference)
{
    return reference + std::remainder(angle - reference, 360.0f);
}

[[nodiscard]] bool isSame(const CameraPose& a, const CameraPose& b)
{
    return a.position == b.position && a.yaw == b.yaw && a.pitch == b.pitch;
}

[[nodiscard]] CameraPathPoint pointAt(const CameraPose& pose, f64 seconds)
{
    CameraPathPoint point;
    point.seconds = static_cast<f32>(seconds);
    point.position = pose.position;
    point.yaw = math::degrees(pose.yaw);
    point.pitch = math::degrees(pose.pitch);
    return point;
}

} // namespace

KAY_REFLECT(CameraPathPoint, "sandbox.CameraPathPoint", 1, KAY_FIELD(seconds), KAY_FIELD(position),
            KAY_FIELD(yaw), KAY_FIELD(pitch))
KAY_REFLECT(CameraPath, "sandbox.CameraPath", 1, KAY_FIELD(points))

CameraPose CameraPath::at(f64 seconds) const
{
    CameraPose pose;
    if (points.empty())
    {
        return pose;
    }
    const auto time = static_cast<f32>(std::clamp(seconds, 0.0, this->seconds()));
    // The first point after `time`, but never the first of all: the curve goes from `to - 1` to `to`.
    const auto after = std::ranges::upper_bound(points, time, {}, &CameraPathPoint::seconds);
    const usize last = points.size() - 1;
    const usize to =
        std::clamp<usize>(static_cast<usize>(after - points.begin()), std::min<usize>(1, last), last);
    const usize from = to > 0 ? to - 1 : 0;
    const CameraPathPoint& a = points[from > 0 ? from - 1 : 0];
    const CameraPathPoint& b = points[from];
    const CameraPathPoint& c = points[to];
    const CameraPathPoint& d = points[std::min(to + 1, last)];
    const f32 length = c.seconds - b.seconds;
    const f32 t = length > 0.0f ? std::clamp((time - b.seconds) / length, 0.0f, 1.0f) : 0.0f;
    const f32 yawC = nearestTurn(c.yaw, b.yaw);
    pose.position = curve(a.position, b.position, c.position, d.position, t);
    pose.yaw = math::radians(curve(nearestTurn(a.yaw, b.yaw), b.yaw, yawC, nearestTurn(d.yaw, yawC), t));
    pose.pitch = math::radians(curve(a.pitch, b.pitch, c.pitch, d.pitch, t));
    return pose;
}

f64 CameraPath::seconds() const
{
    return points.empty() ? 0.0 : static_cast<f64>(points.back().seconds);
}

u32 CameraPath::frames() const
{
    return static_cast<u32>(std::ceil(seconds() * kFrameRate)) + 1;
}

std::optional<CameraPath> loadCameraPath(const std::filesystem::path& file)
{
    const std::string source = toUtf8String(file);
    const std::optional<std::string> text = readTextFile(file);
    const std::optional<io::Json> json = text ? io::Json::parse(*text, source) : std::nullopt;
    std::optional<CameraPath> path = json ? io::fromJson<CameraPath>(*json, source) : std::nullopt;
    if (!path)
    {
        return std::nullopt; // already logged why
    }
    const auto outOfOrder = std::ranges::adjacent_find(path->points, [](const auto& a, const auto& b)
                                                       { return !(b.seconds > a.seconds); });
    if (path->points.empty() || path->points.front().seconds != 0.0f || outOfOrder != path->points.end())
    {
        logError("{}: the points of a path start at 0 seconds and go on in time", source);
        return std::nullopt;
    }
    return path;
}

bool saveCameraPath(const std::filesystem::path& file, const CameraPath& path)
{
    if (path.points.empty())
    {
        logError("{}: the path has no points: the camera has not moved", toUtf8String(file));
        return false;
    }
    const std::optional<std::string> text = io::toJson(path).toText();
    return text && writeBinaryFile(file, std::as_bytes(std::span(*text)));
}

void CameraRecorder::update(const CameraPose& pose, f64 seconds)
{
    if (m_path.points.empty())
    {
        if (!m_start)
        {
            m_start = pose;
        }
        if (isSame(*m_start, pose))
        {
            return;
        }
        m_path.points.push_back(pointAt(*m_start, 0.0));
        m_nextPoint = kInterval;
    }
    m_seconds += seconds;
    if (m_seconds >= m_nextPoint)
    {
        m_path.points.push_back(pointAt(pose, m_seconds));
        m_nextPoint = m_seconds + kInterval;
    }
}

CameraPath CameraRecorder::path() const
{
    CameraPath path = m_path;
    const auto stands = [](const CameraPathPoint& a, const CameraPathPoint& b)
    {
        return a.position == b.position && a.yaw == b.yaw && a.pitch == b.pitch;
    };
    while (path.points.size() > 2 &&
           stands(path.points[path.points.size() - 1], path.points[path.points.size() - 2]))
    {
        path.points.pop_back();
    }
    return path;
}

} // namespace kay::sandbox
