// SPDX-License-Identifier: MIT
#include "kay/scene/VisibleCells.h"

#include <algorithm>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"

namespace kay::scene
{
namespace
{

// What is nearer to the eye than this is behind it, in meters along its axis. Not the near plane: through the
// part of a portal that the near plane cuts one still sees what is beyond.
constexpr f32 kMinDepth = 1e-4f;
// Every portal is a little larger in the image than it is, about two pixels of 1280: for the jitter of the
// TAA and for the rounding.
constexpr f32 kScreenMargin = 0.003f;
// How far on the other side of a portal the eye can be and still look through it from here, in meters.
constexpr f32 kPlaneMargin = 0.01f;

// True when a line of sight that starts in `eye` can leave `cell` through `portal`: from the side of the cell
// to the other one. Without this test one would look back into the room one looks from.
[[nodiscard]] bool looksOut(const assets::Portal& portal, const assets::Cell& cell, const math::Vec3& eye)
{
    math::Vec3 normal(0.0f);
    const usize count = portal.corners.size();
    for (usize i = 0; i < count; ++i)
    {
        normal += glm::cross(portal.corners[i] - portal.corners[0],
                             portal.corners[(i + 1) % count] - portal.corners[0]);
    }
    const f32 length = glm::length(normal);
    const f32 cellSide = glm::dot(cell.bounds.center() - portal.corners[0], normal);
    if (length == 0.0f || cellSide == 0.0f)
    {
        return true;
    }
    const f32 eyeSide = glm::dot(eye - portal.corners[0], normal) / length;
    return (cellSide > 0.0f ? eyeSide : -eyeSide) > -kPlaneMargin;
}

} // namespace

bool ScreenRect::contains(const ScreenRect& other) const
{
    return other.isEmpty() ||
           (min.x <= other.min.x && min.y <= other.min.y && max.x >= other.max.x && max.y >= other.max.y);
}

void ScreenRect::merge(const ScreenRect& other)
{
    if (other.isEmpty())
    {
        return;
    }
    if (isEmpty())
    {
        *this = other;
        return;
    }
    min = glm::min(min, other.min);
    max = glm::max(max, other.max);
}

ScreenRect ScreenRect::intersection(const ScreenRect& other) const
{
    const ScreenRect common{glm::max(min, other.min), glm::min(max, other.max)};
    return common.isEmpty() ? ScreenRect{} : common;
}

ScreenRect projectPolygon(std::span<const math::Vec3> corners, const math::Mat4& clipFromWorld)
{
    ScreenRect rect{math::Vec2(1e30f), math::Vec2(-1e30f)};
    const auto add = [&rect](const math::Vec4& clip)
    {
        const math::Vec2 point = math::Vec2(clip) / clip.w;
        rect.min = glm::min(rect.min, point);
        rect.max = glm::max(rect.max, point);
    };
    // Its corners in front of the eye, and the points where its sides go behind it.
    for (usize i = 0; i < corners.size(); ++i)
    {
        const math::Vec4 from = clipFromWorld * math::Vec4(corners[i], 1.0f);
        const math::Vec4 to = clipFromWorld * math::Vec4(corners[(i + 1) % corners.size()], 1.0f);
        if (from.w >= kMinDepth)
        {
            add(from);
        }
        if ((from.w >= kMinDepth) != (to.w >= kMinDepth))
        {
            math::Vec4 crossing = glm::mix(from, to, (kMinDepth - from.w) / (to.w - from.w));
            crossing.w = kMinDepth;
            add(crossing);
        }
    }
    if (rect.min.x > rect.max.x)
    {
        return {}; // all behind
    }
    rect.min -= kScreenMargin;
    rect.max += kScreenMargin;
    return rect.intersection(ScreenRect::whole());
}

void VisibleCells::update(const CellGraph& graph, const math::Vec3& eye, const math::Mat4& clipFromWorld)
{
    KAY_PROFILE_ZONE("Visible cells");
    const std::span<const assets::Cell> cells = graph.cells();
    m_portals.clear();
    m_rects.assign(cells.size(), ScreenRect{});
    graph.findCells(math::Sphere{eye, kEyeMargin}, m_queue);
    m_everything = m_queue.empty();
    if (m_everything)
    {
        m_count = static_cast<u32>(cells.size());
        return;
    }
    for (const u32 cell : m_queue)
    {
        m_rects[cell] = ScreenRect::whole();
    }
    // The rectangle of a cell only grows, up to sides that are those of the portals: the queue ends, whatever
    // rings the cells make.
    while (!m_queue.empty())
    {
        const u32 cell = m_queue.back();
        m_queue.pop_back();
        for (const u32 index : graph.portalsOf(cell))
        {
            const assets::Portal& portal = graph.portals()[index];
            const u32 next = portal.cells[0] == cell ? portal.cells[1] : portal.cells[0];
            if (!looksOut(portal, cells[cell], eye))
            {
                continue;
            }
            const ScreenRect seen = projectPolygon(portal.corners, clipFromWorld).intersection(m_rects[cell]);
            if (seen.isEmpty())
            {
                continue;
            }
            const auto known = std::ranges::find(m_portals, index, &SeenPortal::portal);
            if (known == m_portals.end())
            {
                m_portals.push_back({index, seen});
            }
            else
            {
                known->rect.merge(seen);
            }
            if (!m_rects[next].contains(seen))
            {
                m_rects[next].merge(seen);
                if (std::ranges::find(m_queue, next) == m_queue.end())
                {
                    m_queue.push_back(next);
                }
            }
        }
    }
    m_count = static_cast<u32>(
        std::ranges::count_if(m_rects, [](const ScreenRect& rect) { return !rect.isEmpty(); }));
}

void VisibleCells::showEverything()
{
    m_everything = true;
    m_count = 0;
    m_rects.clear();
    m_portals.clear();
}

bool VisibleCells::isVisible(u32 cell) const
{
    return m_everything || (cell < m_rects.size() && !m_rects[cell].isEmpty());
}

bool VisibleCells::isVisible(std::span<const u32> cells) const
{
    return m_everything || cells.empty() ||
           std::ranges::any_of(cells, [this](u32 cell) { return isVisible(cell); });
}

ScreenRect VisibleCells::rectOf(u32 cell) const
{
    if (m_everything)
    {
        return ScreenRect::whole();
    }
    return cell < m_rects.size() ? m_rects[cell] : ScreenRect{};
}

} // namespace kay::scene
