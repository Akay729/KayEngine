// SPDX-License-Identifier: MIT
#include "kay/import/CollisionBuilder.h"

#include <algorithm>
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

struct Surface
{
    std::vector<Vec3> positions;
    std::vector<u32> indices;
};

// Drops the points that no triangle uses, and makes one of those in the same place: two parts, or the two
// sides of an edge between faces, have vertices of their own there, and a surface without their edges is
// simpler.
[[nodiscard]] Surface weld(std::span<const Vec3> positions, std::span<const u32> indices)
{
    std::vector<u32> remap(positions.size());
    Surface surface;
    surface.positions.resize(meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(),
                                                         positions.data(), positions.size(), sizeof(Vec3)));
    meshopt_remapVertexBuffer(surface.positions.data(), positions.data(), positions.size(), sizeof(Vec3),
                              remap.data());
    surface.indices.resize(indices.size());
    meshopt_remapIndexBuffer(surface.indices.data(), indices.data(), indices.size(), remap.data());
    return surface;
}

// The triangles of `mesh` in full, without its levels of detail.
[[nodiscard]] Surface surfaceOf(const assets::SceneMesh& mesh)
{
    std::vector<Vec3> positions;
    positions.reserve(mesh.vertices.size());
    for (const assets::MeshVertex& vertex : mesh.vertices)
    {
        positions.emplace_back(vertex.position[0], vertex.position[1], vertex.position[2]);
    }
    std::vector<u32> indices;
    for (const assets::MeshPart& part : mesh.parts)
    {
        const auto first = mesh.indices.begin() + part.firstIndex;
        indices.insert(indices.end(), first, first + part.indexCount);
    }
    return weld(positions, indices);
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
        const Vec3& corner = surface.positions[surface.indices[index]];
        if (glm::length(glm::cross(surface.positions[surface.indices[index + 1]] - corner,
                                   surface.positions[surface.indices[index + 2]] - corner)) > 1e-8f)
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
        const Vec3& a = surface.positions[surface.indices[index]];
        const Vec3& b = surface.positions[surface.indices[index + 1]];
        const Vec3& c = surface.positions[surface.indices[index + 2]];
        const f32 longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
        if (glm::length(glm::cross(b - a, c - a)) > longest * height)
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
                                    &surface.positions.front().x, surface.positions.size(), sizeof(Vec3), 0,
                                    maxError, meshopt_SimplifyErrorAbsolute, nullptr));
    return weld(surface.positions, indices);
}

// The point of `points` for which `measure` is largest.
template <typename Measure>
[[nodiscard]] Vec3 farthest(std::span<const Vec3> points, const Measure& measure)
{
    return *std::ranges::max_element(points, {}, measure);
}

// The convex shape around `points`, at least `thickness` * 2 thick.
[[nodiscard]] CollisionShape solidAround(std::vector<Vec3> points, f32 maxError, f32 thickness)
{
    const math::Aabb bounds = boundsOf(points);
    const CollisionShape box =
        CollisionShape::box(glm::max(bounds.size() * 0.5f, Vec3(thickness)), bounds.center());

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
    f32 tolerance = maxError;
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
    const std::optional<CollisionShape> hull = CollisionShape::convexHull(points, tolerance);
    if (!hull || hull->volume() >= kBoxFill * box.volume())
    {
        return box;
    }
    return *hull;
}

} // namespace

physics::MeshShapes buildCollision(const assets::SceneMesh& mesh, f32 scale)
{
    KAY_ASSERT(scale > 0.0f);
    KAY_PROFILE_ZONE("Build collision");
    const bool byHand = !mesh.collision.indices.empty();
    const Surface full = byHand ? weld(mesh.collision.positions, mesh.collision.indices) : surfaceOf(mesh);
    if (!hasArea(full))
    {
        return {};
    }
    const Vec3 size = boundsOf(full.positions).size();
    const f32 maxError =
        std::min(kMaxCollisionError / scale, kMaxRelativeCollisionError * std::max({size.x, size.y, size.z}));
    Surface simple = byHand ? full : simplify(full, maxError);
    if (!hasArea(simple))
    {
        simple = full;
    }
    physics::MeshShapes shapes;
    shapes.surface = CollisionShape::mesh(simple.positions, simple.indices).value_or(CollisionShape());
    shapes.solid = solidAround(std::move(simple.positions), maxError, CollisionShape::kMinHalfExtent / scale);
    return shapes;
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
