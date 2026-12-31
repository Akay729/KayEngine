// SPDX-License-Identifier: MIT
#include "kay/import/CollisionBuilder.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <meshoptimizer.h>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::import
{
namespace
{

using math::Vec3;
using physics::CollisionShape;
using physics::SurfaceId;

// Of a solid, as a part of the error of the surface.
constexpr f32 kSolidError = 0.25f;

// A corner of the surface. Where two materials meet there are two in the same place, and the simplification
// keeps the line between them.
struct Corner
{
    Vec3 position{0.0f};
    SurfaceId surface = SurfaceId::None;
};
static_assert(sizeof(Corner) == 4 * sizeof(f32)); // without gaps: meshoptimizer compares the bytes

struct Surface
{
    std::vector<Corner> corners;
    std::vector<u32> indices;
};

// Drops the corners that no triangle uses, and makes one of those in the same place: two parts, or the two
// sides of an edge between faces, have vertices of their own there, and a surface without their edges is
// simpler.
[[nodiscard]] Surface weld(std::span<const Corner> corners, std::span<const u32> indices)
{
    std::vector<u32> remap(corners.size());
    Surface surface;
    surface.corners.resize(meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(),
                                                       corners.data(), corners.size(), sizeof(Corner)));
    meshopt_remapVertexBuffer(surface.corners.data(), corners.data(), corners.size(), sizeof(Corner),
                              remap.data());
    surface.indices.resize(indices.size());
    meshopt_remapIndexBuffer(surface.indices.data(), indices.data(), indices.size(), remap.data());
    return surface;
}

// The triangles of `mesh` in full, without its levels of detail.
[[nodiscard]] Surface surfaceOf(const assets::SceneMesh& mesh, std::span<const SurfaceId> surfaces)
{
    std::vector<Corner> corners;
    std::vector<u32> indices;
    for (usize i = 0; i < mesh.parts.size(); ++i)
    {
        const assets::MeshPart& part = mesh.parts[i];
        for (u32 index = part.firstIndex; index < part.firstIndex + part.indexCount; ++index)
        {
            const std::array<f32, 3>& position = mesh.vertices[mesh.indices[index]].position;
            indices.push_back(static_cast<u32>(corners.size()));
            corners.push_back(
                {{position[0], position[1], position[2]}, surfaces.empty() ? SurfaceId::None : surfaces[i]});
        }
    }
    return weld(corners, indices);
}

[[nodiscard]] Surface surfaceByHand(const assets::CollisionTriangles& triangles, SurfaceId surface)
{
    std::vector<Corner> corners;
    corners.reserve(triangles.positions.size());
    for (const Vec3& position : triangles.positions)
    {
        corners.push_back({position, surface});
    }
    return weld(corners, triangles.indices);
}

// Of a triangle, twice.
[[nodiscard]] f32 doubleArea(const Vec3& a, const Vec3& b, const Vec3& c)
{
    return glm::length(glm::cross(b - a, c - a));
}

// The one of the parts that have the largest area together.
[[nodiscard]] SurfaceId mainSurface(const assets::SceneMesh& mesh, std::span<const SurfaceId> surfaces)
{
    std::vector<std::pair<SurfaceId, f32>> areas;
    const auto position = [&mesh](u32 index)
    {
        const std::array<f32, 3>& place = mesh.vertices[mesh.indices[index]].position;
        return Vec3(place[0], place[1], place[2]);
    };
    for (usize i = 0; i < surfaces.size(); ++i)
    {
        f32 area = 0.0f;
        const assets::MeshPart& part = mesh.parts[i];
        for (u32 index = part.firstIndex; index + 2 < part.firstIndex + part.indexCount; index += 3)
        {
            area += doubleArea(position(index), position(index + 1), position(index + 2));
        }
        const auto same = std::ranges::find(areas, surfaces[i], &std::pair<SurfaceId, f32>::first);
        if (same == areas.end())
        {
            areas.emplace_back(surfaces[i], area);
        }
        else
        {
            same->second += area;
        }
    }
    const auto largest = std::ranges::max_element(areas, {}, &std::pair<SurfaceId, f32>::second);
    return largest == areas.end() ? SurfaceId::None : largest->first;
}

[[nodiscard]] std::vector<Vec3> positionsOf(const Surface& surface)
{
    std::vector<Vec3> positions;
    positions.reserve(surface.corners.size());
    for (const Corner& corner : surface.corners)
    {
        positions.push_back(corner.position);
    }
    return positions;
}

// One for each triangle; empty when nobody has said.
[[nodiscard]] std::vector<SurfaceId> triangleSurfaces(const Surface& surface)
{
    std::vector<SurfaceId> surfaces;
    surfaces.reserve(surface.indices.size() / 3);
    for (usize index = 0; index < surface.indices.size(); index += 3)
    {
        surfaces.push_back(surface.corners[surface.indices[index]].surface);
    }
    if (std::ranges::all_of(surfaces, [](SurfaceId id) { return id == SurfaceId::None; }))
    {
        surfaces.clear();
    }
    return surfaces;
}

[[nodiscard]] math::Aabb boundsOf(std::span<const Vec3> positions)
{
    math::Aabb bounds;
    for (const Vec3& position : positions)
    {
        bounds.expand(position);
    }
    return bounds;
}

[[nodiscard]] bool hasArea(const Surface& surface)
{
    for (usize index = 0; index + 2 < surface.indices.size(); index += 3)
    {
        if (doubleArea(surface.corners[surface.indices[index]].position,
                       surface.corners[surface.indices[index + 1]].position,
                       surface.corners[surface.indices[index + 2]].position) > 1e-8f)
        {
            return true;
        }
    }
    return false;
}

// Drops the triangles less than `height` meters high, which are there where a side of one triangle is beside
// those of two others. For meshoptimizer such a triangle closes the border of the surface, and a border that
// is closed can move: the side of a doorway went half a meter into the wall.
void dropSlivers(Surface& surface, f32 height)
{
    usize kept = 0;
    for (usize index = 0; index + 2 < surface.indices.size(); index += 3)
    {
        const Vec3& a = surface.corners[surface.indices[index]].position;
        const Vec3& b = surface.corners[surface.indices[index + 1]].position;
        const Vec3& c = surface.corners[surface.indices[index + 2]].position;
        const f32 longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
        if (doubleArea(a, b, c) > longest * height)
        {
            std::copy_n(surface.indices.begin() + static_cast<std::ptrdiff_t>(index), 3,
                        surface.indices.begin() + static_cast<std::ptrdiff_t>(kept));
            kept += 3;
        }
    }
    surface.indices.resize(kept);
}

// `surface` with as few triangles as the error allows.
[[nodiscard]] Surface simplify(Surface surface, f32 maxError)
{
    dropSlivers(surface, 0.01f * maxError);
    std::vector<u32> indices(surface.indices.size());
    indices.resize(meshopt_simplify(indices.data(), surface.indices.data(), surface.indices.size(),
                                    &surface.corners.front().position.x, surface.corners.size(),
                                    sizeof(Corner), 0, maxError, meshopt_SimplifyErrorAbsolute, nullptr));
    return weld(surface.corners, indices);
}

// The point of `points` for which `measure` is largest.
template <typename Measure>
[[nodiscard]] Vec3 farthest(std::span<const Vec3> points, const Measure& measure)
{
    return *std::ranges::max_element(points, {}, measure);
}

// The convex shape around `points`, at least `thickness` * 2 thick, which leaves none of them out by more
// than `tolerance`.
[[nodiscard]] CollisionShape solidAround(std::vector<Vec3> points, f32 tolerance, f32 thickness,
                                         SurfaceId surface)
{
    const math::Aabb bounds = boundsOf(points);
    const CollisionShape box =
        CollisionShape::box(glm::max(bounds.size() * 0.5f, Vec3(thickness)), bounds.center(), surface);

    // The plane through three points far from each other, and how far the others are from it.
    const Vec3 first = points.front();
    const Vec3 second = farthest(points, [&](const Vec3& point) { return glm::distance(point, first); });
    const Vec3 third = farthest(points, [&](const Vec3& point)
                                { return glm::length(glm::cross(point - first, second - first)); });
    const Vec3 across = glm::cross(second - first, third - first);
    if (glm::length(across) <= 1e-8f)
    {
        return box; // a line, or a point
    }
    const Vec3 normal = glm::normalize(across);
    const auto height = [&](const Vec3& point)
    {
        return std::abs(glm::dot(point - first, normal));
    };
    if (height(farthest(points, height)) < 2.0f * thickness)
    {
        const usize count = points.size();
        for (usize index = 0; index < count; ++index)
        {
            points.push_back(points[index] + normal * thickness);
            points[index] -= normal * thickness;
        }
        tolerance = 0.2f * thickness;
    }
    const std::optional<CollisionShape> hull = CollisionShape::convexHull(points, tolerance, surface);
    if (!hull || hull->volume() >= kBoxFill * box.volume())
    {
        return box;
    }
    return *hull;
}

} // namespace

physics::MeshShapes buildCollision(const assets::SceneMesh& mesh, f32 scale,
                                   std::span<const SurfaceId> surfaces)
{
    KAY_ASSERT(scale > 0.0f);
    KAY_ASSERT_MSG(surfaces.empty() || surfaces.size() == mesh.parts.size(), "One surface for each part");
    KAY_PROFILE_ZONE("Build collision");
    const bool byHand = !mesh.collision.indices.empty();
    const SurfaceId main = mainSurface(mesh, surfaces);
    const Surface full = byHand ? surfaceByHand(mesh.collision, main) : surfaceOf(mesh, surfaces);
    if (!hasArea(full))
    {
        return {};
    }
    const Vec3 size = boundsOf(positionsOf(full)).size();
    const f32 maxError =
        std::min(kMaxCollisionError / scale, kMaxRelativeCollisionError * std::max({size.x, size.y, size.z}));
    Surface simple = byHand ? full : simplify(full, maxError);
    if (!hasArea(simple))
    {
        simple = full;
    }
    physics::MeshShapes shapes;
    shapes.surface = CollisionShape::mesh(positionsOf(simple), simple.indices, triangleSurfaces(simple))
                         .value_or(CollisionShape());
    // Around the full mesh, and closer: a chair stands on the ends of its legs, and with one of them a
    // centimeter shorter it leans as soon as somebody touches it.
    shapes.solid =
        solidAround(positionsOf(full), kSolidError * maxError, CollisionShape::kMinHalfExtent / scale, main);
    return shapes;
}

std::vector<SurfaceId> partSurfaces(const assets::SceneMesh& mesh,
                                    std::span<const assets::Material> materials)
{
    std::vector<SurfaceId> surfaces;
    surfaces.reserve(mesh.parts.size());
    for (const assets::MeshPart& part : mesh.parts)
    {
        surfaces.push_back(part.material < materials.size()
                               ? physics::surfaceId(materials[part.material].surface)
                               : SurfaceId::None);
    }
    return surfaces;
}

std::vector<f32> largestScales(const assets::SceneAsset& asset)
{
    std::vector<f32> scales(asset.meshes.size());
    for (const assets::Node& node : asset.nodes)
    {
        if (node.mesh == assets::kNoIndex)
        {
            continue;
        }
        const math::Mat3 world(math::matrixFromColumns(node.worldTransform));
        scales[node.mesh] = std::max(
            {scales[node.mesh], glm::length(world[0]), glm::length(world[1]), glm::length(world[2])});
    }
    std::ranges::replace(scales, 0.0f, 1.0f);
    return scales;
}

assets::CookedCollision saveCollision(const physics::MeshShapes& shapes)
{
    assets::CookedCollision cooked;
    cooked.format = CollisionShape::formatVersion();
    if (shapes.surface)
    {
        shapes.surface.save(cooked.surface);
    }
    if (shapes.solid)
    {
        shapes.solid.save(cooked.solid);
    }
    return cooked;
}

} // namespace kay::import
