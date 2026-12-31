// SPDX-License-Identifier: MIT
#include "kay/scene/CellGraph.h"

#include <algorithm>
#include <limits>

#include <glm/common.hpp>
#include <glm/matrix.hpp>

#include "kay/core/Assert.h"
#include "kay/core/Memory.h"

namespace kay::scene
{
namespace
{

// Floats put the border of a cell a little aside: a point this close to a cell is in it, in meters.
constexpr f32 kBorder = 0.001f;

// The edges of the volume behind the planes of `cell`: along the line where two of its faces meet, what the
// other planes leave.
[[nodiscard]] std::vector<CellGraph::Edge> findEdges(const assets::Cell& cell)
{
    std::vector<CellGraph::Edge> edges;
    const std::vector<math::Plane>& planes = cell.planes;
    const f32 longest = glm::length(cell.bounds.size()); // also for planes that do not close the volume
    const math::Vec3 center = cell.bounds.center();
    for (usize i = 0; i < planes.size(); ++i)
    {
        for (usize j = i + 1; j < planes.size(); ++j)
        {
            const math::Vec3 cross = glm::cross(planes[i].normal, planes[j].normal);
            const f32 squared = glm::dot(cross, cross);
            if (squared < 1e-8f)
            {
                continue; // parallel
            }
            const math::Vec3 direction = cross / glm::sqrt(squared);
            math::Vec3 point = (planes[i].offset * glm::cross(cross, planes[j].normal) +
                                planes[j].offset * glm::cross(planes[i].normal, cross)) /
                               squared;
            point += direction * glm::dot(center - point, direction); // near the cell
            f32 from = -longest;
            f32 to = longest;
            for (usize k = 0; k < planes.size() && from < to; ++k)
            {
                if (k == i || k == j)
                {
                    continue;
                }
                const f32 distance = planes[k].distance(point) + kBorder;
                const f32 slope = glm::dot(planes[k].normal, direction);
                if (glm::abs(slope) < 1e-6f)
                {
                    to = distance < 0.0f ? from : to;
                }
                else if (slope > 0.0f)
                {
                    from = glm::max(from, -distance / slope);
                }
                else
                {
                    to = glm::min(to, -distance / slope);
                }
            }
            if (to - from > kBorder * 10.0f)
            {
                edges.push_back({point + direction * from, point + direction * to});
            }
        }
    }
    return edges;
}

} // namespace

u32 CellGraph::add(std::span<const assets::Cell> cells, std::span<const assets::Portal> portals,
                   const math::Mat4& world)
{
    const auto first = static_cast<u32>(m_cells.size());
    const math::Mat3 normals = glm::transpose(glm::inverse(math::Mat3(world)));
    const auto place = [&world](const math::Vec3& point)
    {
        return math::Vec3(world * math::Vec4(point, 1.0f));
    };
    for (const assets::Cell& source : cells)
    {
        assets::Cell& cell = m_cells.emplace_back(source);
        Links& links = m_links.emplace_back();
        links.edges = findEdges(source);
        if (world == math::Mat4(1.0f))
        {
            continue;
        }
        for (math::Plane& plane : cell.planes)
        {
            const math::Vec3 point = place(plane.normal * -plane.offset);
            plane.normal = glm::normalize(normals * plane.normal);
            plane.offset = -glm::dot(plane.normal, point);
        }
        cell.bounds = {};
        for (Edge& edge : links.edges)
        {
            for (math::Vec3& end : edge)
            {
                end = place(end);
                cell.bounds.expand(end);
            }
        }
    }
    for (const assets::Portal& source : portals)
    {
        const auto index = static_cast<u32>(m_portals.size());
        assets::Portal& portal = m_portals.emplace_back(source);
        for (u32& cell : portal.cells)
        {
            KAY_ASSERT_MSG(cell < cells.size(), "CellGraph::add: a portal of a cell that is not there");
            cell += first;
            m_links[cell].portals.push_back(index);
        }
        for (math::Vec3& corner : portal.corners)
        {
            corner = place(corner);
        }
    }
    return first;
}

std::span<const u32> CellGraph::portalsOf(u32 cell) const
{
    KAY_ASSERT_MSG(cell < m_links.size(), "CellGraph: no cell has this number");
    return m_links[cell].portals;
}

std::span<const CellGraph::Edge> CellGraph::edgesOf(u32 cell) const
{
    KAY_ASSERT_MSG(cell < m_links.size(), "CellGraph: no cell has this number");
    return m_links[cell].edges;
}

u32 CellGraph::cellAt(const math::Vec3& point) const
{
    const auto holds = [&point](const assets::Cell& cell)
    {
        return glm::all(glm::greaterThanEqual(point, cell.bounds.min - kBorder)) &&
               glm::all(glm::lessThanEqual(point, cell.bounds.max + kBorder)) &&
               std::ranges::all_of(cell.planes, [&point](const math::Plane& plane)
                                   { return plane.distance(point) >= -kBorder; });
    };
    const auto found = std::ranges::find_if(m_cells, holds);
    return found != m_cells.end() ? static_cast<u32>(found - m_cells.begin()) : kNoCell;
}

void CellGraph::findCells(const math::Aabb& box, std::vector<u32>& cells) const
{
    cells.clear();
    if (box.isEmpty())
    {
        return;
    }
    const math::Vec3 center = box.center();
    const math::Vec3 half = glm::max(box.size() * 0.5f - kCellMargin, math::Vec3(0.0f));
    for (u32 i = 0; i < m_cells.size(); ++i)
    {
        const assets::Cell& cell = m_cells[i];
        if (glm::all(glm::lessThanEqual(center - half, cell.bounds.max + kBorder)) &&
            glm::all(glm::greaterThanEqual(center + half, cell.bounds.min - kBorder)) &&
            std::ranges::all_of(
                cell.planes, [&](const math::Plane& plane)
                { return plane.distance(center) + glm::dot(half, glm::abs(plane.normal)) >= -kBorder; }))
        {
            cells.push_back(i);
        }
    }
}

void CellGraph::findCells(const math::Sphere& sphere, std::vector<u32>& cells) const
{
    cells.clear();
    for (u32 i = 0; i < m_cells.size(); ++i)
    {
        const assets::Cell& cell = m_cells[i];
        const math::Vec3 nearest = glm::clamp(sphere.center, cell.bounds.min, cell.bounds.max);
        const math::Vec3 toNearest = nearest - sphere.center;
        if (glm::dot(toNearest, toNearest) <= sphere.radius * sphere.radius &&
            std::ranges::all_of(cell.planes, [&sphere](const math::Plane& plane)
                                { return plane.distance(sphere.center) >= -sphere.radius; }))
        {
            cells.push_back(i);
        }
    }
}

u64 CellGraph::systemMemoryBytes() const
{
    u64 bytes = heapBytes(m_cells) + heapBytes(m_portals) + heapBytes(m_links);
    for (const assets::Cell& cell : m_cells)
    {
        bytes += heapBytes(cell.name) + heapBytes(cell.planes);
    }
    for (const assets::Portal& portal : m_portals)
    {
        bytes += heapBytes(portal.name) + heapBytes(portal.corners);
    }
    for (const Links& links : m_links)
    {
        bytes += heapBytes(links.portals) + heapBytes(links.edges);
    }
    return bytes;
}

} // namespace kay::scene
