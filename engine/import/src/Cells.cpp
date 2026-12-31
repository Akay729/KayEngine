// SPDX-License-Identifier: MIT
#include "Cells.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::import
{
namespace
{

using assets::Cell;
using assets::kNoIndex;
using assets::Portal;
using assets::SceneAsset;
using math::Plane;
using math::Vec2;
using math::Vec3;

constexpr std::string_view kCellPrefix = "cell.";
constexpr std::string_view kPortalPrefix = "portal.";

// How far from where it should be a point can be, in meters: what editors and 32-bit floats get wrong.
constexpr f32 kTolerance = 0.005f;
// The normals of the triangles of a flat face are closer than this, as the cosine of the angle.
constexpr f32 kSameNormal = 0.99999f;
// A cell is tested with all its planes, for everything that moves: a sphere is not a cell.
constexpr usize kMaxPlanes = 64;
// A portal farther than this from one of its cells is probably in the wrong place.
constexpr f32 kMaxPortalGap = 0.5f;

using Triangle = std::array<Vec3, 3>;

// The triangles of the mesh of `node`, in the space of the scene.
[[nodiscard]] std::vector<Triangle> worldTriangles(const SceneAsset& asset, const assets::Node& node)
{
    const math::Mat4 world = math::matrixFromColumns(node.worldTransform);
    const assets::SceneMesh& mesh = asset.meshes[node.mesh];
    std::vector<Triangle> triangles;
    triangles.reserve(mesh.indices.size() / 3);
    for (usize i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        Triangle& triangle = triangles.emplace_back();
        for (usize corner = 0; corner < 3; ++corner)
        {
            const std::array<f32, 3>& position = mesh.vertices[mesh.indices[i + corner]].position;
            triangle[corner] = Vec3(world * math::Vec4(position[0], position[1], position[2], 1.0f));
        }
    }
    return triangles;
}

// Twice the area long, and nothing for a triangle with no area.
[[nodiscard]] Vec3 areaVector(const Triangle& triangle)
{
    return glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
}

// Fills the planes and the bounds of `cell` with the convex volume inside `triangles`. The side that each of
// them faces does not count. What is wrong, or nothing.
[[nodiscard]] std::optional<std::string> makeVolume(const std::vector<Triangle>& triangles, Cell& cell)
{
    Vec3 center(0.0f);
    for (const Triangle& triangle : triangles)
    {
        for (const Vec3& corner : triangle)
        {
            cell.bounds.expand(corner);
            center += corner;
        }
    }
    center /= static_cast<f32>(std::max<usize>(triangles.size() * 3, 1));
    for (const Triangle& triangle : triangles)
    {
        const Vec3 normal = areaVector(triangle);
        const f32 length = glm::length(normal);
        if (length < kTolerance * kTolerance)
        {
            continue;
        }
        Plane plane;
        plane.normal = normal / length;
        plane.offset = -glm::dot(plane.normal, triangle[0]);
        if (plane.distance(center) < 0.0f)
        {
            plane.normal = -plane.normal;
            plane.offset = -plane.offset;
        }
        if (plane.distance(center) < kTolerance)
        {
            return "its mesh holds no volume";
        }
        for (const Triangle& other : triangles)
        {
            if (std::ranges::any_of(other, [&plane](const Vec3& corner)
                                    { return plane.distance(corner) < -kTolerance; }))
            {
                return "its mesh is not convex: divide it into cells that are";
            }
        }
        if (std::ranges::any_of(cell.planes,
                                [&plane](const Plane& known)
                                {
                                    return glm::dot(known.normal, plane.normal) > kSameNormal &&
                                           std::abs(known.offset - plane.offset) < kTolerance;
                                }))
        {
            continue;
        }
        if (cell.planes.size() == kMaxPlanes)
        {
            return std::format("its mesh has more than {} faces", kMaxPlanes);
        }
        cell.planes.push_back(plane);
    }
    return cell.planes.size() < 4 ? std::optional<std::string>("its mesh holds no volume") : std::nullopt;
}

// The corners of the polygon that `triangles` make, in order around it. What is wrong, or nothing.
[[nodiscard]] std::optional<std::string> makePolygon(const std::vector<Triangle>& triangles,
                                                     std::vector<Vec3>& corners)
{
    Vec3 normal(0.0f);
    f32 area = 0.0f;
    for (const Triangle& triangle : triangles)
    {
        const Vec3 vector = areaVector(triangle);
        area += glm::length(vector) * 0.5f;
        normal = glm::length(vector) > glm::length(normal) ? vector : normal;
    }
    if (area < kTolerance * kTolerance)
    {
        return "its mesh has no surface";
    }
    normal = glm::normalize(normal);
    const Vec3 origin = triangles.front().front();
    const Vec3 along = glm::normalize(
        glm::cross(normal, std::abs(normal.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f)));
    const Vec3 across = glm::cross(normal, along);

    struct Point
    {
        Vec2 flat;
        Vec3 position;
    };
    std::vector<Point> points;
    for (const Triangle& triangle : triangles)
    {
        for (const Vec3& corner : triangle)
        {
            const Vec3 offset = corner - origin;
            if (std::abs(glm::dot(offset, normal)) > kTolerance)
            {
                return "its mesh is not flat";
            }
            const Vec2 flat(glm::dot(offset, along), glm::dot(offset, across));
            if (std::ranges::none_of(points, [&flat](const Point& known)
                                     { return glm::distance(known.flat, flat) < kTolerance; }))
            {
                points.push_back({flat, corner});
            }
        }
    }
    // The convex hull, by Andrew's monotone chain: the lower side from the left, then the upper one back.
    std::ranges::sort(points, [](const Point& a, const Point& b)
                      { return a.flat.x != b.flat.x ? a.flat.x < b.flat.x : a.flat.y < b.flat.y; });
    std::vector<Point> hull;
    const auto addSide = [&hull](const auto& side)
    {
        const usize start = hull.size();
        for (const Point& point : side)
        {
            // Those that the side leaves behind, or on the way.
            while (hull.size() >= start + 2)
            {
                const Vec2 last = hull.back().flat - hull[hull.size() - 2].flat;
                const Vec2 next = point.flat - hull.back().flat;
                if (last.x * next.y - last.y * next.x > kTolerance * kTolerance)
                {
                    break;
                }
                hull.pop_back();
            }
            hull.push_back(point);
        }
        hull.pop_back(); // where the other side starts
    };
    addSide(points);
    std::ranges::reverse(points);
    addSide(points);

    f32 hullArea = 0.0f;
    for (usize i = 0; i < hull.size(); ++i)
    {
        const Vec2& a = hull[i].flat;
        const Vec2& b = hull[(i + 1) % hull.size()].flat;
        hullArea += (a.x * b.y - a.y * b.x) * 0.5f;
    }
    if (hull.size() < 3 || hullArea < kTolerance * kTolerance)
    {
        return "its mesh has no surface";
    }
    if (area < hullArea * 0.99f)
    {
        return "its mesh is not convex: divide it into portals that are";
    }
    for (const Point& point : hull)
    {
        corners.push_back(point.position);
    }
    return std::nullopt;
}

// Meters from `point` to the inside of `cell`, 0 for one that is there.
[[nodiscard]] f32 distanceTo(const Cell& cell, const Vec3& point)
{
    f32 distance = 0.0f;
    for (const Plane& plane : cell.planes)
    {
        distance = std::max(distance, -plane.distance(point));
    }
    return distance;
}

// The cells that the name of a portal joins, "<cell>.<cell>" or "<cell>.<cell>.<anything>". What is wrong, or
// nothing.
[[nodiscard]] std::optional<std::string> readEnds(const std::vector<Cell>& cells, std::string_view name,
                                                  std::array<u32, 2>& ends)
{
    for (u32& end : ends)
    {
        const std::string_view cellName = name.substr(0, name.find('.'));
        const auto found = std::ranges::find(cells, cellName, &Cell::name);
        if (cellName.empty())
        {
            return "its name does not say which two cells it joins: portal.<cell>.<cell>";
        }
        if (found == cells.end())
        {
            return std::format("there is no cell '{}'", cellName);
        }
        end = static_cast<u32>(found - cells.begin());
        name.remove_prefix(std::min(cellName.size() + 1, name.size()));
    }
    return ends[0] == ends[1] ? std::optional<std::string>("it joins a cell with itself") : std::nullopt;
}

// Takes away the meshes of `candidates`, one flag for each mesh, that no node uses any more.
void removeMeshes(SceneAsset& asset, std::vector<bool> candidates)
{
    for (const assets::Node& node : asset.nodes)
    {
        if (node.mesh != kNoIndex)
        {
            candidates[node.mesh] = false;
        }
    }
    std::vector<u32> places(asset.meshes.size());
    u32 kept = 0;
    for (usize i = 0; i < asset.meshes.size(); ++i)
    {
        places[i] = kept;
        if (!candidates[i])
        {
            if (kept != i)
            {
                asset.meshes[kept] = std::move(asset.meshes[i]);
            }
            ++kept;
        }
    }
    asset.meshes.resize(kept);
    for (assets::Node& node : asset.nodes)
    {
        node.mesh = node.mesh != kNoIndex ? places[node.mesh] : kNoIndex;
    }
}

} // namespace

bool extractCells(SceneAsset& asset, std::string_view path)
{
    const auto refuse = [path](const assets::Node& node, std::string_view why)
    {
        logError("Cannot load {}: node '{}': {}", path, node.name, why);
        return false;
    };
    // First the cells, which the portals name.
    std::vector<bool> meshes(asset.meshes.size());
    std::vector<u32> portals;
    for (u32 i = 0; i < asset.nodes.size(); ++i)
    {
        assets::Node& node = asset.nodes[i];
        const bool isPortal = node.name.starts_with(kPortalPrefix);
        if (!isPortal && !node.name.starts_with(kCellPrefix))
        {
            continue;
        }
        if (node.mesh == kNoIndex)
        {
            return refuse(node, "it has no mesh to give its shape");
        }
        meshes[node.mesh] = true;
        if (isPortal)
        {
            portals.push_back(i);
            continue;
        }
        Cell cell;
        cell.name = node.name.substr(kCellPrefix.size());
        if (cell.name.empty() || cell.name.find('.') != std::string::npos)
        {
            return refuse(node, "the name of a cell cannot be empty or have dots, such as the .001 that "
                                "Blender gives to a copy");
        }
        if (std::ranges::find(asset.cells, cell.name, &Cell::name) != asset.cells.end())
        {
            return refuse(node, "another cell has the same name");
        }
        if (const std::optional<std::string> problem = makeVolume(worldTriangles(asset, node), cell))
        {
            return refuse(node, *problem);
        }
        node.mesh = kNoIndex;
        asset.cells.push_back(std::move(cell));
    }
    for (const u32 index : portals)
    {
        assets::Node& node = asset.nodes[index];
        Portal portal;
        portal.name = node.name.substr(kPortalPrefix.size());
        std::optional<std::string> problem = readEnds(asset.cells, portal.name, portal.cells);
        if (!problem)
        {
            problem = makePolygon(worldTriangles(asset, node), portal.corners);
        }
        if (problem)
        {
            return refuse(node, *problem);
        }
        Vec3 center(0.0f);
        for (const Vec3& corner : portal.corners)
        {
            center += corner / static_cast<f32>(portal.corners.size());
        }
        for (const u32 cell : portal.cells)
        {
            const f32 distance = distanceTo(asset.cells[cell], center);
            if (distance > kMaxPortalGap)
            {
                logWarn("{}: the portal '{}' is {:.1f} m away from the cell '{}'", path, portal.name,
                        distance, asset.cells[cell].name);
            }
        }
        node.mesh = kNoIndex;
        asset.portals.push_back(std::move(portal));
    }
    if (!asset.cells.empty())
    {
        removeMeshes(asset, std::move(meshes));
    }
    return true;
}

} // namespace kay::import
