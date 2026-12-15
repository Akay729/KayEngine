// SPDX-License-Identifier: MIT
#include "kay/render/DebugDraw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "kay/core/Log.h"
#include "kay/math/Math.h"

namespace kay::render
{
namespace
{

using math::Mat4;
using math::Vec3;
using math::Vec4;

// The lines of a circle, and those from the apex of a cone to its circle.
constexpr usize kCircleLines = 32;
constexpr usize kConeSides = 8;
// The head of an arrow, as a part of its length, and half its width, as a part of the head's length.
constexpr f32 kArrowHeadLength = 0.2f;
constexpr f32 kArrowHeadWidth = 0.4f;

// Pixels between a point and its label.
constexpr f32 kLabelOffset = 6.0f;
// A label farther than this from the center of the image, in halves of its size, cannot be seen.
constexpr f32 kMaxLabelDistance = 2.0f;

// The two unit vectors that make a right-angled frame with the unit vector `axis`.
struct Perpendicular
{
    Vec3 right;
    Vec3 up;
};

[[nodiscard]] Perpendicular perpendicularTo(const Vec3& axis)
{
    const Vec3 helper = std::abs(axis.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 right = glm::normalize(glm::cross(axis, helper));
    return Perpendicular{right, glm::cross(right, axis)};
}

// The circle of `radius` meters around `center`, in the plane of two unit vectors at right angles.
[[nodiscard]] std::array<DebugLine, kCircleLines> circle(const Vec3& center, const Vec3& right,
                                                         const Vec3& up, f32 radius, DebugColor color)
{
    const auto point = [&](usize i)
    {
        const f32 angle =
            2.0f * math::kPi * static_cast<f32>(i % kCircleLines) / static_cast<f32>(kCircleLines);
        return center + radius * (std::cos(angle) * right + std::sin(angle) * up);
    };
    std::array<DebugLine, kCircleLines> lines;
    for (usize i = 0; i < kCircleLines; ++i)
    {
        lines[i] = DebugLine{point(i), point(i + 1), color};
    }
    return lines;
}

// The 12 edges of a solid with the corners of a box: corner i is on the second side of the x, y and z axis
// when bits 0, 1 and 2 of i are set. The ends of an edge differ in one bit.
[[nodiscard]] std::array<DebugLine, 12> edges(const std::array<Vec3, 8>& corners, DebugColor color)
{
    std::array<DebugLine, 12> lines;
    usize count = 0;
    for (u32 corner = 0; corner < 8; ++corner)
    {
        for (const u32 axis : {1u, 2u, 4u})
        {
            if ((corner & axis) == 0)
            {
                lines[count++] = DebugLine{corners[corner], corners[corner | axis], color};
            }
        }
    }
    return lines;
}

// Takes `elapsed` off the seconds of each shape, and keeps those that still have some.
template <typename Shape>
void dropExpired(std::vector<Shape>& shapes, std::vector<f32>& seconds, f32 elapsed)
{
    usize kept = 0;
    for (usize i = 0; i < shapes.size(); ++i)
    {
        const f32 left = seconds[i] - elapsed;
        if (left > 0.0f)
        {
            if (kept != i)
            {
                shapes[kept] = std::move(shapes[i]);
            }
            seconds[kept] = left;
            ++kept;
        }
    }
    shapes.resize(kept);
    seconds.resize(kept);
}

// Moves as many shapes as fit within `limit`, the first ones, from `added` to the end of `shown`. False when
// some were left out.
template <typename Shape>
[[nodiscard]] bool append(std::vector<Shape>& shown, std::vector<f32>& shownSeconds,
                          std::vector<Shape>& added, std::vector<f32>& addedSeconds, usize limit)
{
    const usize count = std::min(added.size(), limit - std::min(limit, shown.size()));
    const auto end = static_cast<std::ptrdiff_t>(count);
    shown.insert(shown.end(), std::make_move_iterator(added.begin()),
                 std::make_move_iterator(added.begin() + end));
    shownSeconds.insert(shownSeconds.end(), addedSeconds.begin(), addedSeconds.begin() + end);
    return count == added.size();
}

} // namespace

void DebugDraw::Shapes::clear()
{
    lines.clear();
    lineSeconds.clear();
    labels.clear();
    labelSeconds.clear();
}

void DebugDraw::add(std::span<const DebugLine> lines, f32 seconds)
{
    const std::lock_guard lock(m_mutex);
    if (m_added.lines.size() + lines.size() > kMaxLines)
    {
        m_lost = true;
        return;
    }
    m_added.lines.insert(m_added.lines.end(), lines.begin(), lines.end());
    m_added.lineSeconds.insert(m_added.lineSeconds.end(), lines.size(), seconds);
}

void DebugDraw::line(const Vec3& from, const Vec3& to, DebugColor color, f32 seconds)
{
    const DebugLine added{from, to, color};
    add(std::span(&added, 1), seconds);
}

void DebugDraw::box(const math::Aabb& box, DebugColor color, f32 seconds)
{
    this->box(Mat4(1.0f), box, color, seconds);
}

void DebugDraw::box(const Mat4& world, const math::Aabb& box, DebugColor color, f32 seconds)
{
    if (box.isEmpty())
    {
        return;
    }
    std::array<Vec3, 8> corners;
    for (u32 i = 0; i < 8; ++i)
    {
        const Vec3 corner((i & 1) != 0 ? box.max.x : box.min.x, (i & 2) != 0 ? box.max.y : box.min.y,
                          (i & 4) != 0 ? box.max.z : box.min.z);
        corners[i] = Vec3(world * Vec4(corner, 1.0f));
    }
    add(edges(corners, color), seconds);
}

void DebugDraw::sphere(const math::Sphere& sphere, DebugColor color, f32 seconds)
{
    const Vec3 x(1.0f, 0.0f, 0.0f);
    const Vec3 y(0.0f, 1.0f, 0.0f);
    const Vec3 z(0.0f, 0.0f, 1.0f);
    std::array<DebugLine, 3 * kCircleLines> lines;
    auto end = lines.begin();
    for (const auto& [right, up] : {std::pair{x, y}, std::pair{y, z}, std::pair{z, x}})
    {
        end = std::ranges::copy(circle(sphere.center, right, up, sphere.radius, color), end).out;
    }
    add(lines, seconds);
}

void DebugDraw::cone(const Vec3& apex, const Vec3& axis, f32 halfAngle, f32 length, DebugColor color,
                     f32 seconds)
{
    const Perpendicular sides = perpendicularTo(axis);
    const Vec3 center = apex + axis * (length * std::cos(halfAngle));
    const auto rim = circle(center, sides.right, sides.up, length * std::sin(halfAngle), color);
    std::array<DebugLine, kCircleLines + kConeSides> lines;
    std::ranges::copy(rim, lines.begin());
    for (usize i = 0; i < kConeSides; ++i)
    {
        lines[kCircleLines + i] = DebugLine{apex, rim[i * kCircleLines / kConeSides].from, color};
    }
    add(lines, seconds);
}

void DebugDraw::arrow(const Vec3& from, const Vec3& to, DebugColor color, f32 seconds)
{
    const f32 length = glm::length(to - from);
    if (!(length > 0.0f))
    {
        return; // it points nowhere
    }
    const Vec3 direction = (to - from) / length;
    const Perpendicular sides = perpendicularTo(direction);
    const f32 headLength = kArrowHeadLength * length;
    const Vec3 neck = to - direction * headLength;
    const Vec3 right = sides.right * (kArrowHeadWidth * headLength);
    const Vec3 up = sides.up * (kArrowHeadWidth * headLength);
    const std::array<DebugLine, 5> lines = {DebugLine{from, to, color}, DebugLine{to, neck + right, color},
                                            DebugLine{to, neck - right, color},
                                            DebugLine{to, neck + up, color}, DebugLine{to, neck - up, color}};
    add(lines, seconds);
}

void DebugDraw::frustum(const Mat4& clipFromWorld, f32 distance, DebugColor color, f32 seconds)
{
    // With reversed Z the corners of the image at depth 1 are points of the near plane. At depth 0,
    // infinitely far, the inverse gives a direction instead of a point (w is 0), one meter long along the
    // camera's axis.
    const Mat4 worldFromClip = glm::inverse(clipFromWorld);
    std::array<Vec3, 8> corners;
    for (u32 i = 0; i < 4; ++i)
    {
        const f32 x = (i & 1) != 0 ? 1.0f : -1.0f;
        const f32 y = (i & 2) != 0 ? 1.0f : -1.0f;
        const Vec4 onNearPlane = worldFromClip * Vec4(x, y, 1.0f, 1.0f);
        const Vec4 outward = worldFromClip * Vec4(x, y, 0.0f, 1.0f);
        corners[i] = Vec3(onNearPlane) / onNearPlane.w;
        corners[i + 4] = corners[i] + Vec3(outward) * distance;
    }
    add(edges(corners, color), seconds);
}

void DebugDraw::label(const Vec3& position, std::string_view text, DebugColor color, f32 seconds)
{
    const std::lock_guard lock(m_mutex);
    if (m_added.labels.size() == kMaxLabels)
    {
        m_lost = true;
        return;
    }
    m_added.labels.push_back(DebugLabel{position, std::string(text), color});
    m_added.labelSeconds.push_back(seconds);
}

void DebugDraw::clear()
{
    m_shown.clear();
    const std::lock_guard lock(m_mutex);
    m_added.clear();
}

void DebugDraw::beginFrame(f32 deltaSeconds)
{
    dropExpired(m_shown.lines, m_shown.lineSeconds, deltaSeconds);
    dropExpired(m_shown.labels, m_shown.labelSeconds, deltaSeconds);

    const std::lock_guard lock(m_mutex);
    const bool allLines =
        append(m_shown.lines, m_shown.lineSeconds, m_added.lines, m_added.lineSeconds, kMaxLines);
    const bool allLabels =
        append(m_shown.labels, m_shown.labelSeconds, m_added.labels, m_added.labelSeconds, kMaxLabels);
    m_added.clear();
    // One warning for each time the limits are reached, however many frames they stay reached.
    const bool lost = m_lost || !allLines || !allLabels;
    if (lost && !m_warned)
    {
        logWarn("DebugDraw: more than {} lines or {} labels: the others are not drawn", kMaxLines,
                kMaxLabels);
    }
    m_warned = lost;
    m_lost = false;
}

void drawDebugLabels(std::span<const DebugLabel> labels, const RenderCamera& camera)
{
    if (labels.empty())
    {
        return;
    }
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const Mat4 clipFromWorld = camera.projection * camera.view;
    for (const DebugLabel& label : labels)
    {
        // w is the distance along the camera's axis.
        const Vec4 clip = clipFromWorld * Vec4(label.position, 1.0f);
        if (!(clip.w >= camera.nearPlane) || std::abs(clip.x) > kMaxLabelDistance * clip.w ||
            std::abs(clip.y) > kMaxLabelDistance * clip.w)
        {
            continue;
        }
        const f32 x = (0.5f + 0.5f * clip.x / clip.w) * screen.x + kLabelOffset;
        const f32 y = (0.5f - 0.5f * clip.y / clip.w) * screen.y;
        const char* const text = label.text.data();
        const char* const end = text + label.text.size();
        // A dark copy just below keeps the text readable over light surfaces.
        list.AddText(ImVec2(x + 1.0f, y + 1.0f), IM_COL32(0, 0, 0, 220), text, end);
        list.AddText(ImVec2(x, y), IM_COL32(label.color.red, label.color.green, label.color.blue, 255), text,
                     end);
    }
}

} // namespace kay::render
