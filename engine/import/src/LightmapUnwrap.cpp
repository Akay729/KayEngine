// SPDX-License-Identifier: MIT
#include "kay/import/LightmapUnwrap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Xatlas.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/math/Math.h"

namespace kay::import
{
namespace
{

using assets::LightmapLayout;
using assets::MeshPart;
using assets::MeshVertex;
using assets::SceneMesh;
using Corners = std::array<math::Vec2, 3>;

// The free texels around a layout: two that touch on a page have a pair of them between their charts, as many
// as a bilinear filter needs.
constexpr u32 kBorder = 1;
// The free texels between the charts, besides those that a bilinear filter reads. They make up for the
// rounding of the uvs, too.
constexpr u32 kPadding = 1;
// How far from a chart the filter reads a texel that counts: one texel, without those whose weight would be
// less than one in sixteen.
constexpr f32 kFilterReach = 15.0f / 16.0f;

// The fractions of the surface of a file's uvs that can be wrong: numbers that lose their last digits.
constexpr f64 kMaxFlatFraction = 0.001;
constexpr f64 kMaxFoldedFraction = 0.001;
// Of the texels that two charts share: who made the uvs may have thought of larger textures.
constexpr f64 kMaxSharedFraction = 0.01;
// How far past the unit square, as a fraction of it.
constexpr f32 kUnitTolerance = 0.001f;

// The texels for a length of 1 in the space where xatlas works. Its limits are absolute numbers: here it
// leaves out of the charts the triangles smaller than about a hundredth of a texel across, whatever the unit
// of the mesh. With more of them in the charts, a mesh of 200,000 triangles takes ten times as long, and
// nine times the texels, for 0.2% of its surface.
constexpr f32 kTexelsPerLibraryUnit = 20.0f;

// The times that a layout is made smaller, until it fits.
constexpr u32 kMaxFittingSteps = 16;

[[nodiscard]] math::Vec3 positionOf(const MeshVertex& vertex)
{
    return {vertex.position[0], vertex.position[1], vertex.position[2]};
}

// Calls `visit` with the three vertices of each triangle of the parts, without the levels of detail.
template <typename Visit>
void forEachTriangle(const SceneMesh& mesh, const Visit& visit)
{
    for (const MeshPart& part : mesh.parts)
    {
        for (u32 first = part.firstIndex; first < part.firstIndex + part.indexCount; first += 3)
        {
            visit(std::array<u32, 3>{mesh.indices[first], mesh.indices[first + 1], mesh.indices[first + 2]});
        }
    }
}

[[nodiscard]] f64 areaOf(const SceneMesh& mesh, const std::array<u32, 3>& triangle)
{
    const math::Vec3 a = positionOf(mesh.vertices[triangle[0]]);
    return 0.5 * f64{glm::length(glm::cross(positionOf(mesh.vertices[triangle[1]]) - a,
                                            positionOf(mesh.vertices[triangle[2]]) - a))};
}

// Twice the area of a triangle on the layout, negative when it is turned over.
[[nodiscard]] f32 doubleArea(const Corners& corners)
{
    const math::Vec2 u = corners[1] - corners[0];
    const math::Vec2 v = corners[2] - corners[0];
    return u.x * v.y - u.y * v.x;
}

// From 0 to 1 over the rectangle, as the numbers of LightmapLayout::uvs.
[[nodiscard]] std::array<u16, 2> packUv(const math::Vec2& uv)
{
    const math::Vec2 scaled = glm::round(glm::clamp(uv, 0.0f, 1.0f) * 65535.0f);
    return {static_cast<u16>(scaled.x), static_cast<u16>(scaled.y)};
}

// Whether the triangle and the square of side 2 * `reach` around `center` have more than a border in common.
[[nodiscard]] bool touches(const Corners& corners, const math::Vec2& center, f32 reach)
{
    const auto isApart = [&](const math::Vec2& axis)
    {
        const f32 radius = reach * (std::abs(axis.x) + std::abs(axis.y));
        const f32 a = glm::dot(axis, corners[0] - center);
        const f32 b = glm::dot(axis, corners[1] - center);
        const f32 c = glm::dot(axis, corners[2] - center);
        return radius > 0.0f && (std::min({a, b, c}) >= radius || std::max({a, b, c}) <= -radius);
    };
    const auto across = [](const math::Vec2& edge)
    {
        return math::Vec2(-edge.y, edge.x);
    };
    return !isApart({1.0f, 0.0f}) && !isApart({0.0f, 1.0f}) && !isApart(across(corners[1] - corners[0])) &&
           !isApart(across(corners[2] - corners[1])) && !isApart(across(corners[0] - corners[2]));
}

// Whether `point` is inside the triangle, and not on its border.
[[nodiscard]] bool contains(const Corners& corners, const math::Vec2& point)
{
    constexpr f32 kInside = 1e-4f;
    const f32 whole = doubleArea(corners);
    if (whole == 0.0f)
    {
        return false;
    }
    return doubleArea({corners[0], corners[1], point}) / whole > kInside &&
           doubleArea({corners[1], corners[2], point}) / whole > kInside &&
           doubleArea({corners[2], corners[0], point}) / whole > kInside;
}

// The sets of vertices that the triangles join.
class VertexSets
{
public:
    explicit VertexSets(usize count) : m_parents(count) { std::iota(m_parents.begin(), m_parents.end(), 0u); }

    [[nodiscard]] u32 find(u32 vertex)
    {
        while (m_parents[vertex] != vertex)
        {
            m_parents[vertex] = m_parents[m_parents[vertex]];
            vertex = m_parents[vertex];
        }
        return vertex;
    }
    void join(u32 a, u32 b) { m_parents[find(a)] = find(b); }

private:
    std::vector<u32> m_parents;
};

// The chart of each vertex, as the number of one of its vertices: triangles are in the same one when they
// have a vertex in the same place both of the mesh and of the layout.
[[nodiscard]] std::vector<u32> chartsOf(const SceneMesh& mesh)
{
    VertexSets sets(mesh.vertices.size());
    forEachTriangle(mesh,
                    [&](const std::array<u32, 3>& triangle)
                    {
                        sets.join(triangle[0], triangle[1]);
                        sets.join(triangle[1], triangle[2]);
                    });
    // Vertices that only the normals or the other uvs keep apart.
    std::vector<u32> order(mesh.vertices.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto placeOf = [&mesh](u32 vertex)
    {
        return std::pair(mesh.vertices[vertex].position, mesh.lightmap.uvs[vertex]);
    };
    std::ranges::sort(order, {}, placeOf);
    for (usize i = 1; i < order.size(); ++i)
    {
        if (placeOf(order[i - 1]) == placeOf(order[i]))
        {
            sets.join(order[i - 1], order[i]);
        }
    }
    std::vector<u32> charts(mesh.vertices.size());
    for (u32 vertex = 0; vertex < charts.size(); ++vertex)
    {
        charts[vertex] = sets.find(vertex);
    }
    return charts;
}

// The layout that the second uvs of the file make, when they are good for a lightmap.
[[nodiscard]] std::optional<LightmapLayout> layoutOfFile(const SceneMesh& mesh,
                                                         const LightmapUnwrapOptions& options)
{
    if (mesh.secondUvs.empty())
    {
        return std::nullopt;
    }
    KAY_ASSERT(mesh.secondUvs.size() == mesh.vertices.size());
    const auto refuse = [&mesh](std::string_view why) -> std::optional<LightmapLayout>
    {
        logInfo("Mesh '{}': its second uvs are not those of a lightmap: {}", mesh.name, why);
        return std::nullopt;
    };
    const auto isInside = [](f32 value)
    {
        return value >= -kUnitTolerance && value <= 1.0f + kUnitTolerance;
    }; // false for a NaN
    if (!std::ranges::all_of(mesh.secondUvs, [&](const std::array<f32, 2>& uv)
                             { return isInside(uv[0]) && isInside(uv[1]); }))
    {
        return refuse("they go out of the unit square");
    }
    f64 surface = 0.0;
    f64 flat = 0.0; // the surface that has no place on the layout
    f64 covered = 0.0;
    forEachTriangle(mesh,
                    [&](const std::array<u32, 3>& triangle)
                    {
                        Corners corners{};
                        for (usize i = 0; i < 3; ++i)
                        {
                            const std::array<f32, 2>& uv = mesh.secondUvs[triangle[i]];
                            corners[i] = {uv[0], uv[1]};
                        }
                        const f64 area = areaOf(mesh, triangle);
                        const f64 uvArea = 0.5 * std::abs(f64{doubleArea(corners)});
                        surface += area;
                        covered += uvArea;
                        flat += uvArea < 1e-12 ? area : 0.0;
                    });
    if (covered <= 0.0 || flat > surface * kMaxFlatFraction)
    {
        return refuse("a part of the surface has no place there");
    }

    // A square with as many texels as the surface asks for, on the average.
    const f64 wanted = f64{options.texelsPerUnit} * std::sqrt(surface / covered);
    const u32 largest = options.maxSide - 2 * kBorder;
    const auto side = static_cast<u32>(std::clamp(std::ceil(wanted), 1.0, static_cast<f64>(largest)));
    LightmapLayout layout;
    layout.width = side + 2 * kBorder;
    layout.height = layout.width;
    layout.texelsPerUnit = static_cast<f32>(static_cast<f64>(side) * std::sqrt(covered / surface));
    layout.uvs.reserve(mesh.vertices.size());
    for (const std::array<f32, 2>& uv : mesh.secondUvs)
    {
        const math::Vec2 texel = glm::clamp(math::Vec2(uv[0], uv[1]), 0.0f, 1.0f) * static_cast<f32>(side) +
                                 static_cast<f32>(kBorder);
        layout.uvs.push_back(packUv(texel / static_cast<f32>(layout.width)));
    }
    SceneMesh candidate;
    candidate.vertices = mesh.vertices;
    candidate.indices = mesh.indices;
    candidate.parts = mesh.parts;
    candidate.lightmap = std::move(layout);
    const LightmapLayoutReport report = checkLightmapLayout(candidate);
    if (static_cast<f64>(report.folded) > static_cast<f64>(report.covered) * kMaxFoldedFraction)
    {
        return refuse("some pieces of the surface are over others");
    }
    if (static_cast<f64>(report.shared) > static_cast<f64>(report.covered) * kMaxSharedFraction)
    {
        return refuse(std::format("its pieces are too near to each other for {} x {} texels", side, side));
    }
    return std::move(candidate.lightmap);
}

struct AtlasDeleter
{
    void operator()(xatlas::Atlas* atlas) const { xatlas::Destroy(atlas); }
};
using AtlasPointer = std::unique_ptr<xatlas::Atlas, AtlasDeleter>;

// Cuts the surface into charts and places them. nullptr when the library refuses the mesh. `scale` is how
// much smaller than asked the charts are, to fit.
[[nodiscard]] AtlasPointer placeCharts(const SceneMesh& mesh, std::span<const u32> indices,
                                       const LightmapUnwrapOptions& options, f32& scale)
{
    std::vector<math::Vec3> positions;
    positions.reserve(mesh.vertices.size());
    for (const MeshVertex& vertex : mesh.vertices)
    {
        positions.push_back(positionOf(vertex) * (options.texelsPerUnit / kTexelsPerLibraryUnit));
    }
    xatlas::MeshDecl source;
    source.vertexPositionData = positions.data();
    source.vertexPositionStride = sizeof(math::Vec3);
    source.vertexNormalData = mesh.vertices.front().normal.data();
    source.vertexNormalStride = sizeof(MeshVertex);
    source.vertexCount = static_cast<u32>(mesh.vertices.size());
    source.indexData = indices.data();
    source.indexCount = static_cast<u32>(indices.size());
    source.indexFormat = xatlas::IndexFormat::UInt32;
    AtlasPointer atlas(xatlas::Create());
    if (xatlas::AddMesh(atlas.get(), source) != xatlas::AddMeshError::Success)
    {
        return nullptr;
    }
    xatlas::ComputeCharts(atlas.get());
    xatlas::PackOptions pack;
    pack.padding = kPadding;
    scale = 1.0f;
    const u32 largest = options.maxSide - 2 * kBorder;
    for (u32 step = 0; step < kMaxFittingSteps; ++step)
    {
        pack.texelsPerUnit = scale * kTexelsPerLibraryUnit;
        xatlas::PackCharts(atlas.get(), pack);
        const u32 side = std::max(atlas->width, atlas->height);
        if (atlas->meshCount != 1 || side == 0)
        {
            return nullptr;
        }
        if (side <= largest)
        {
            return atlas;
        }
        scale *= 0.98f * static_cast<f32>(largest) / static_cast<f32>(side);
    }
    return nullptr;
}

// The triangles without an area, or nearly, are in no chart. Each of them goes into a single point of the
// layout, where a chart has one of its corners: with its corners in different charts it would lie over
// everything between them. False when there are no charts.
[[nodiscard]] bool placeFlatTriangles(const xatlas::Mesh& laid, std::span<const MeshVertex> vertices,
                                      std::span<std::array<u16, 2>> uvs)
{
    std::map<std::array<f32, 3>, std::array<u16, 2>> places; // of the corners of the charts
    for (u32 i = 0; i < laid.vertexCount; ++i)
    {
        if (laid.vertexArray[i].chartIndex >= 0)
        {
            places.emplace(vertices[i].position, uvs[i]);
        }
    }
    if (places.empty())
    {
        return false;
    }
    // Only triangles like these have such vertices, and those that share one go together.
    VertexSets sets(laid.vertexCount);
    for (u32 first = 0; first < laid.indexCount; first += 3)
    {
        const u32* const triangle = laid.indexArray + first;
        if (laid.vertexArray[triangle[0]].chartIndex < 0)
        {
            sets.join(triangle[0], triangle[1]);
            sets.join(triangle[1], triangle[2]);
        }
    }
    std::map<u32, std::array<u16, 2>> points; // by the set
    for (u32 i = 0; i < laid.vertexCount; ++i)
    {
        if (laid.vertexArray[i].chartIndex < 0)
        {
            if (const auto place = places.find(vertices[i].position); place != places.end())
            {
                points.emplace(sets.find(i), place->second);
            }
        }
    }
    for (u32 i = 0; i < laid.vertexCount; ++i)
    {
        if (laid.vertexArray[i].chartIndex < 0)
        {
            uvs[i] = points.try_emplace(sets.find(i), places.begin()->second).first->second;
        }
    }
    return true;
}

} // namespace

LightmapLayoutSource unwrapLightmap(SceneMesh& mesh, const LightmapUnwrapOptions& options)
{
    KAY_PROFILE_ZONE("Unwrap for the lightmaps");
    KAY_ASSERT_MSG(options.texelsPerUnit > 0.0f && std::isfinite(options.texelsPerUnit),
                   "unwrapLightmap needs a density");
    KAY_ASSERT_MSG(options.maxSide > 2 * kBorder && options.maxSide <= assets::kMaxLightmapSide,
                   "unwrapLightmap: no lightmap has this side");
    mesh.lightmap = {};
    if (mesh.indices.empty())
    {
        return LightmapLayoutSource::None;
    }
    if (std::optional<LightmapLayout> layout = layoutOfFile(mesh, options))
    {
        mesh.lightmap = std::move(*layout);
        return LightmapLayoutSource::File;
    }

    // The triangles of the parts, one part after the other: those that come out are in the same order.
    std::vector<u32> indices;
    indices.reserve(mesh.indices.size());
    for (const MeshPart& part : mesh.parts)
    {
        KAY_ASSERT_MSG(part.lodCount == 0, "unwrapLightmap comes before the levels of detail");
        const auto first = mesh.indices.begin() + static_cast<std::ptrdiff_t>(part.firstIndex);
        indices.insert(indices.end(), first, first + static_cast<std::ptrdiff_t>(part.indexCount));
    }
    f32 scale = 1.0f;
    const AtlasPointer atlas = placeCharts(mesh, indices, options, scale);
    if (atlas == nullptr || atlas->meshes[0].indexCount != indices.size())
    {
        logWarn("Mesh '{}' has no lightmap: its surface cannot be laid flat", mesh.name);
        return LightmapLayoutSource::None;
    }
    if (scale < 1.0f)
    {
        logWarn("Mesh '{}' does not fit a lightmap of {} texels: it has {:.0f}% of the density it should",
                mesh.name, options.maxSide, f64{scale} * 100.0);
    }

    const xatlas::Mesh& result = atlas->meshes[0];
    const std::span<const xatlas::Vertex> laid(result.vertexArray, result.vertexCount);
    LightmapLayout layout;
    layout.width = atlas->width + 2 * kBorder;
    layout.height = atlas->height + 2 * kBorder;
    layout.texelsPerUnit = options.texelsPerUnit * scale;
    const math::Vec2 size(static_cast<f32>(layout.width), static_cast<f32>(layout.height));
    bool complete = true;
    layout.uvs.reserve(laid.size());
    std::vector<MeshVertex> vertices;
    vertices.reserve(laid.size());
    for (const xatlas::Vertex& vertex : laid)
    {
        vertices.push_back(mesh.vertices[vertex.xref]);
        layout.uvs.push_back(
            packUv((math::Vec2(vertex.uv[0], vertex.uv[1]) + static_cast<f32>(kBorder)) / size));
        complete = complete && vertex.chartIndex >= 0;
    }
    if (!complete && !placeFlatTriangles(result, vertices, layout.uvs))
    {
        logWarn("Mesh '{}' has no lightmap: its triangles have no area", mesh.name);
        return LightmapLayoutSource::None;
    }

    u32 next = 0;
    for (MeshPart& part : mesh.parts)
    {
        part.firstIndex = std::exchange(next, next + part.indexCount);
    }
    mesh.indices.assign(result.indexArray, result.indexArray + result.indexCount);
    mesh.vertices = std::move(vertices);
    mesh.secondUvs.clear();
    mesh.lightmap = std::move(layout);
    return LightmapLayoutSource::Computed;
}

LightmapLayoutReport checkLightmapLayout(const SceneMesh& mesh)
{
    KAY_PROFILE_ZONE("Check lightmap layout");
    LightmapLayoutReport report;
    const LightmapLayout& layout = mesh.lightmap;
    if (layout.isEmpty())
    {
        return report;
    }
    KAY_ASSERT(layout.uvs.size() == mesh.vertices.size());
    const std::vector<u32> charts = chartsOf(mesh);

    constexpr u32 kNobody = assets::kNoIndex;
    constexpr u32 kShared = kNobody - 1;
    const usize texels = usize{layout.width} * layout.height;
    std::vector<u32> readers(texels, kNobody); // the chart for which the filter reads a texel
    std::vector<u8> covers(texels, 0);         // the triangles at the center of a texel, up to two
    std::vector<bool> isCounted(mesh.vertices.size(), false);
    const math::Vec2 scale =
        math::Vec2(static_cast<f32>(layout.width), static_cast<f32>(layout.height)) / 65535.0f;
    forEachTriangle(mesh,
                    [&](const std::array<u32, 3>& triangle)
                    {
                        Corners corners{};
                        for (usize i = 0; i < 3; ++i)
                        {
                            const std::array<u16, 2>& uv = layout.uvs[triangle[i]];
                            corners[i] = math::Vec2(static_cast<f32>(uv[0]), static_cast<f32>(uv[1])) * scale;
                        }
                        const u32 chart = charts[triangle[0]];
                        if (!isCounted[chart])
                        {
                            isCounted[chart] = true;
                            ++report.charts;
                        }
                        const math::Vec2 low = glm::min(glm::min(corners[0], corners[1]), corners[2]);
                        const math::Vec2 high = glm::max(glm::max(corners[0], corners[1]), corners[2]);
                        const auto first = [](f32 value)
                        {
                            return static_cast<u32>(std::max(value - 1.5f, 0.0f));
                        };
                        const auto end = [](f32 value, u32 count)
                        {
                            return std::min(static_cast<u32>(value + 2.5f), count);
                        };
                        for (u32 y = first(low.y); y < end(high.y, layout.height); ++y)
                        {
                            for (u32 x = first(low.x); x < end(high.x, layout.width); ++x)
                            {
                                const math::Vec2 center(static_cast<f32>(x) + 0.5f,
                                                        static_cast<f32>(y) + 0.5f);
                                if (!touches(corners, center, kFilterReach))
                                {
                                    continue;
                                }
                                const usize texel = usize{y} * layout.width + x;
                                if (readers[texel] == kNobody)
                                {
                                    readers[texel] = chart;
                                }
                                else if (readers[texel] != chart && readers[texel] != kShared)
                                {
                                    readers[texel] = kShared;
                                    ++report.shared;
                                }
                                if (covers[texel] < 2 && contains(corners, center))
                                {
                                    ++covers[texel];
                                    report.covered += covers[texel] == 1 ? 1u : 0u;
                                    report.folded += covers[texel] == 2 ? 1u : 0u;
                                }
                            }
                        }
                    });
    return report;
}

} // namespace kay::import
