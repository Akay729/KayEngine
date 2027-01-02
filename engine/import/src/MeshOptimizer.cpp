// SPDX-License-Identifier: MIT
#include "kay/import/MeshOptimizer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

#include <meshoptimizer.h>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::import
{
namespace
{

using assets::MeshLod;
using assets::MeshPart;
using assets::MeshVertex;
using assets::SceneMesh;

// How much worse for the vertex cache the order may get, to draw first what covers the rest: 5%.
constexpr f32 kOverdrawThreshold = 1.05f;

// The triangles of a level of detail, as a fraction of those of the level before.
constexpr f32 kLodStep = 0.4f;
// A level that keeps more than this fraction of the level before is not worth its indices.
constexpr f32 kLodWorth = 0.75f;
// No level for fewer triangles than this: a draw costs more than they do.
constexpr usize kMinLodTriangles = 64;
// The largest error of a level, as a fraction of the longest side of the part. A level with more is only
// drawn when the part is a few pixels wide, and there the ones before already have few triangles.
constexpr f32 kMaxLodError = 0.1f;
// How much a change of the normals counts in the error, next to the distance of the surface: a change of 1,
// about 60 degrees, as much as this fraction of the longest side of the part. Chosen on the test room, drawn
// with errors of a pixel: with 0.02 the armchairs have visible patches of light, with 1 one pixel in two
// thousand changes visibly and the triangles are still a quarter of all, with 2 they are more and the image
// is no better.
constexpr f32 kNormalWeight = 1.0f;

[[nodiscard]] std::span<u32> indicesOf(SceneMesh& mesh, const MeshPart& part)
{
    return std::span(mesh.indices).subspan(part.firstIndex, part.indexCount);
}

[[nodiscard]] const f32* positions(const SceneMesh& mesh)
{
    return mesh.vertices.front().position.data();
}

// Puts each vertex where `remap` says, among `count`, and the indices with them.
void moveVertices(SceneMesh& mesh, std::span<const u32> remap, usize count)
{
    const auto moved = [&]<typename T>(const std::vector<T>& values)
    {
        std::vector<T> result(count);
        meshopt_remapVertexBuffer(result.data(), values.data(), values.size(), sizeof(T), remap.data());
        return result;
    };
    mesh.vertices = moved(mesh.vertices);
    if (!mesh.lightmap.uvs.empty())
    {
        mesh.lightmap.uvs = moved(mesh.lightmap.uvs);
    }
    meshopt_remapIndexBuffer(mesh.indices.data(), mesh.indices.data(), mesh.indices.size(), remap.data());
}

// Makes one of the vertices that are equal to the last bit, and drops the unused ones. Those on two sides of
// a cut of the lightmap are not equal.
void mergeVertices(SceneMesh& mesh)
{
    const std::array<meshopt_Stream, 2> streams = {
        meshopt_Stream{mesh.vertices.data(), sizeof(MeshVertex), sizeof(MeshVertex)},
        meshopt_Stream{mesh.lightmap.uvs.data(), sizeof(mesh.lightmap.uvs.front()),
                       sizeof(mesh.lightmap.uvs.front())}};
    std::vector<u32> remap(mesh.vertices.size());
    const usize count = meshopt_generateVertexRemapMulti(remap.data(), mesh.indices.data(),
                                                         mesh.indices.size(), mesh.vertices.size(),
                                                         streams.data(), mesh.lightmap.uvs.empty() ? 1 : 2);
    moveVertices(mesh, remap, count);
}

// Puts the triangles in the order for the vertex cache and then for the overdraw.
void orderTriangles(const SceneMesh& mesh, std::span<u32> indices)
{
    std::vector<u32> ordered(indices.size());
    meshopt_optimizeVertexCache(ordered.data(), indices.data(), indices.size(), mesh.vertices.size());
    meshopt_optimizeOverdraw(indices.data(), ordered.data(), ordered.size(), positions(mesh),
                             mesh.vertices.size(), sizeof(MeshVertex), kOverdrawThreshold);
}

// Appends the levels of detail of `part` to the indices of the mesh. Each is made from the full part, so that
// its error is the distance from it and not from the level before.
void addLevelsOfDetail(SceneMesh& mesh, MeshPart& part)
{
    const std::vector<u32> full(mesh.indices.begin() + part.firstIndex,
                                mesh.indices.begin() + part.firstIndex + part.indexCount);
    const math::Vec3 size = part.bounds.isEmpty() ? math::Vec3(0.0f) : part.bounds.size();
    const f32 longestSide = std::max({size.x, size.y, size.z});
    if (longestSide <= 0.0f)
    {
        return;
    }
    constexpr std::array<f32, 3> kWeights = {kNormalWeight, kNormalWeight, kNormalWeight};
    // Sparse: the part uses a few of the vertices of the mesh. Absolute: the errors are in meters.
    constexpr u32 kOptions = meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute;

    std::vector<u32> level(full.size());
    usize previousCount = full.size();
    f32 previousError = 0.0f;
    while (part.lodCount < assets::kMaxMeshLods)
    {
        const usize target = static_cast<usize>(static_cast<f32>(previousCount / 3) * kLodStep) * 3;
        if (target < kMinLodTriangles * 3)
        {
            break;
        }
        f32 error = 0.0f;
        level.resize(full.size());
        level.resize(meshopt_simplifyWithAttributes(
            level.data(), full.data(), full.size(), positions(mesh), mesh.vertices.size(), sizeof(MeshVertex),
            mesh.vertices.front().normal.data(), sizeof(MeshVertex), kWeights.data(), kWeights.size(),
            nullptr, target, longestSide * kMaxLodError, kOptions, &error));
        if (level.empty() || static_cast<f32>(level.size()) > static_cast<f32>(previousCount) * kLodWorth)
        {
            break; // the shape does not get simpler than this
        }
        orderTriangles(mesh, level);
        // The levels are drawn in the order of their errors: a simpler one never says that it is more
        // precise.
        previousError = std::max(previousError, error);
        previousCount = level.size();
        part.lods[part.lodCount] =
            MeshLod{static_cast<u32>(mesh.indices.size()), static_cast<u32>(level.size()), previousError};
        ++part.lodCount;
        mesh.indices.insert(mesh.indices.end(), level.begin(), level.end());
    }
}

// An edge as its triangle runs along it.
struct Edge
{
    u32 from = 0;
    u32 to = 0;

    [[nodiscard]] auto operator<=>(const Edge& other) const = default;
};

// The pieces of a surface: the triangles reachable from each other through a shared vertex, as sets of
// vertices.
class Pieces
{
public:
    explicit Pieces(usize vertexCount) : m_parents(vertexCount)
    {
        std::iota(m_parents.begin(), m_parents.end(), 0u);
    }

    // The vertex that stands for the piece of `vertex`.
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

} // namespace

bool isClosedPart(const SceneMesh& mesh, const MeshPart& part)
{
    if (part.indexCount == 0)
    {
        return false;
    }
    // A vertex number for each place: the vertices split by a seam of the normals or of the uvs come
    // together.
    std::vector<u32> places(mesh.vertices.size());
    meshopt_generatePositionRemap(places.data(), positions(mesh), mesh.vertices.size(), sizeof(MeshVertex));

    std::vector<Edge> edges;
    edges.reserve(part.indexCount);
    Pieces pieces(mesh.vertices.size());
    const std::span<const u32> indices = std::span(mesh.indices).subspan(part.firstIndex, part.indexCount);
    for (usize first = 0; first < indices.size(); first += 3)
    {
        const std::array<u32, 3> corners = {places[indices[first]], places[indices[first + 1]],
                                            places[indices[first + 2]]};
        if (corners[0] == corners[1] || corners[1] == corners[2] || corners[2] == corners[0])
        {
            continue; // a triangle without an area, which covers nothing
        }
        for (usize i = 0; i < 3; ++i)
        {
            edges.push_back({corners[i], corners[(i + 1) % 3]});
        }
        pieces.join(corners[0], corners[1]);
        pieces.join(corners[1], corners[2]);
    }
    std::ranges::sort(edges);
    if (edges.empty() || std::ranges::adjacent_find(edges) != edges.end())
    {
        return false; // two triangles run along an edge in the same direction
    }
    if (!std::ranges::all_of(edges, [&edges](const Edge& edge)
                             { return std::ranges::binary_search(edges, Edge{edge.to, edge.from}); }))
    {
        return false; // an edge with a triangle on one side only
    }

    // Six times the volume of each piece, as the sum of the tetrahedra between its triangles and a point: any
    // point does, and one close to the part loses the fewest digits. Front faces outside make it positive.
    std::vector<f64> volumes(mesh.vertices.size(), 0.0);
    const std::array<f32, 3> origin = mesh.vertices[indices[0]].position;
    for (usize first = 0; first < indices.size(); first += 3)
    {
        std::array<std::array<f64, 3>, 3> p{};
        for (usize corner = 0; corner < 3; ++corner)
        {
            const std::array<f32, 3>& position = mesh.vertices[indices[first + corner]].position;
            for (usize axis = 0; axis < 3; ++axis)
            {
                p[corner][axis] = f64{position[axis]} - f64{origin[axis]};
            }
        }
        volumes[pieces.find(places[indices[first]])] += p[0][0] * (p[1][1] * p[2][2] - p[1][2] * p[2][1]) +
                                                        p[0][1] * (p[1][2] * p[2][0] - p[1][0] * p[2][2]) +
                                                        p[0][2] * (p[1][0] * p[2][1] - p[1][1] * p[2][0]);
    }
    return std::ranges::all_of(edges,
                               [&](const Edge& edge) { return volumes[pieces.find(edge.from)] > 0.0; });
}

f32 measureUvDensity(const SceneMesh& mesh, const MeshPart& part)
{
    // Below this, in m⁻², the uvs of a triangle are one point.
    constexpr f64 kOnePoint = 1e-12;
    // How much of the surface may be more stretched than the answer says.
    constexpr f64 kLeftOut = 0.05;
    struct Piece
    {
        f64 squared = 0.0; // the density, squared
        f64 area = 0.0;
    };
    std::vector<Piece> pieces;
    pieces.reserve(part.indexCount / 3);
    f64 total = 0.0;
    for (u32 i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
    {
        const std::array<const assets::MeshVertex*, 3> corners = {&mesh.vertices[mesh.indices[i]],
                                                                  &mesh.vertices[mesh.indices[i + 1]],
                                                                  &mesh.vertices[mesh.indices[i + 2]]};
        const auto position = [&corners](usize corner)
        {
            const std::array<f32, 3>& p = corners[corner]->position;
            return glm::dvec3(p[0], p[1], p[2]);
        };
        const auto uv = [&corners](usize corner)
        {
            return glm::dvec2(corners[corner]->uv[0], corners[corner]->uv[1]);
        };
        const f64 area = 0.5 * glm::length(glm::cross(position(1) - position(0), position(2) - position(0)));
        const glm::dvec2 a = uv(1) - uv(0);
        const glm::dvec2 b = uv(2) - uv(0);
        const f64 uvArea = 0.5 * std::abs(a.x * b.y - a.y * b.x);
        if (area > 0.0 && uvArea > area * kOnePoint)
        {
            pieces.push_back({uvArea / area, area});
            total += area;
        }
    }
    std::ranges::sort(pieces, [](const Piece& a, const Piece& b)
                      { return a.squared != b.squared ? a.squared < b.squared : a.area < b.area; });
    f64 passed = 0.0;
    for (const Piece& piece : pieces)
    {
        passed += piece.area;
        if (passed >= total * kLeftOut)
        {
            return static_cast<f32>(std::sqrt(piece.squared));
        }
    }
    return 0.0f; // no piece at all
}

void optimizeMesh(SceneMesh& mesh, const MeshOptimizerOptions& options)
{
    KAY_PROFILE_ZONE("Optimize mesh");
    KAY_ASSERT_MSG(mesh.lightmap.uvs.empty() || mesh.lightmap.uvs.size() == mesh.vertices.size(),
                   "optimizeMesh: a layout on the lightmaps has a uv for each vertex");
    mesh.secondUvs.clear(); // for unwrapLightmap, which comes before
    if (mesh.indices.empty())
    {
        mesh.vertices.clear();
        mesh.parts.clear();
        mesh.bounds = {};
        return;
    }
    // The indices of the full parts only, one part after the other.
    std::vector<u32> indices;
    indices.reserve(mesh.indices.size());
    for (MeshPart& part : mesh.parts)
    {
        KAY_ASSERT_MSG(usize{part.firstIndex} + part.indexCount <= mesh.indices.size() &&
                           part.indexCount % 3 == 0,
                       "optimizeMesh: a part is not a list of triangles of the mesh");
        const std::span<const u32> old = indicesOf(mesh, part);
        part.firstIndex = static_cast<u32>(indices.size());
        part.closed = false;
        part.lodCount = 0;
        part.lods = {};
        indices.insert(indices.end(), old.begin(), old.end());
    }
    mesh.indices = std::move(indices);
    mergeVertices(mesh);
    assets::computeBounds(mesh);
    for (MeshPart& part : mesh.parts)
    {
        part.closed = options.closedParts && isClosedPart(mesh, part);
        part.uvDensity = measureUvDensity(mesh, part);
        orderTriangles(mesh, indicesOf(mesh, part));
    }
    if (options.levelsOfDetail)
    {
        for (MeshPart& part : mesh.parts)
        {
            addLevelsOfDetail(mesh, part);
        }
    }
    // The levels of detail come after the full parts, so these decide the order of the vertices.
    std::vector<u32> remap(mesh.vertices.size());
    const usize used = meshopt_optimizeVertexFetchRemap(remap.data(), mesh.indices.data(),
                                                        mesh.indices.size(), mesh.vertices.size());
    moveVertices(mesh, remap, used);
}

} // namespace kay::import
