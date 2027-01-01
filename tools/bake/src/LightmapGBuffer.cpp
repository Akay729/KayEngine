// SPDX-License-Identifier: MIT
#include "kay/bake/LightmapGBuffer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <numeric>
#include <span>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::bake
{
namespace
{

using math::Vec3;

// A texel in the units of the rasterizer. The uvs of a layout are fractions of 65535 of its sides: in these
// units both the vertices and the centers of the texels are whole numbers, so whether a center is inside a
// triangle is an exact answer, and two triangles with a common edge never leave a center out. With sides of
// at most kMaxLightmapSide texels a coordinate takes 29 bits and a product of two 57.
constexpr i64 kTexelUnits = 2 * 65535;
static_assert(assets::kMaxLightmapSide <= 2048);

struct UnitPoint
{
    i64 x = 0;
    i64 y = 0;
};

[[nodiscard]] UnitPoint operator-(const UnitPoint& a, const UnitPoint& b)
{
    return {a.x - b.x, a.y - b.y};
}

[[nodiscard]] i64 cross(const UnitPoint& a, const UnitPoint& b)
{
    return a.x * b.y - a.y * b.x;
}

// In texels.
struct Point
{
    f64 x = 0.0;
    f64 y = 0.0;
};

[[nodiscard]] Point operator-(const Point& a, const Point& b)
{
    return {a.x - b.x, a.y - b.y};
}

[[nodiscard]] f64 cross(const Point& a, const Point& b)
{
    return a.x * b.y - a.y * b.x;
}

// A whole number of texels comes out exact.
[[nodiscard]] Point toTexels(const UnitPoint& point)
{
    return {static_cast<f64>(point.x) / static_cast<f64>(kTexelUnits),
            static_cast<f64>(point.y) / static_cast<f64>(kTexelUnits)};
}

// What is left of a triangle after some cuts: convex, with its corners in order.
class Polygon
{
public:
    void clear() { m_count = 0; }

    void add(const Point& point)
    {
        // The four sides of a texel leave at most 7 corners to a triangle. More come only from rounding, one
        // on top of the other, and the area does not need them.
        if (m_count < m_points.size())
        {
            m_points[m_count++] = point;
        }
    }

    [[nodiscard]] std::span<const Point> points() const { return {m_points.data(), m_count}; }

private:
    std::array<Point, 12> m_points;
    usize m_count = 0;
};

// Cuts `polygon` along the line where `axis` is `line`: `before` gets what is under it, `after` the rest. The
// corners on the line go to both, and the new ones are exactly on it.
void split(const Polygon& polygon, f64 Point::* axis, f64 line, Polygon& before, Polygon& after)
{
    before.clear();
    after.clear();
    const std::span<const Point> points = polygon.points();
    for (usize i = 0; i < points.size(); ++i)
    {
        const Point& a = points[i];
        const Point& b = points[i + 1 < points.size() ? i + 1 : 0];
        const f64 toA = a.*axis - line;
        const f64 toB = b.*axis - line;
        if (toA <= 0.0)
        {
            before.add(a);
        }
        if (toA >= 0.0)
        {
            after.add(a);
        }
        if ((toA < 0.0 && toB > 0.0) || (toA > 0.0 && toB < 0.0))
        {
            const f64 t = toA / (toA - toB);
            Point crossing{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            crossing.*axis = line;
            before.add(crossing);
            after.add(crossing);
        }
    }
}

struct Piece
{
    f64 area = 0.0; // in texels; negative when the corners turn the other way
    Point centroid;
};

[[nodiscard]] Piece measure(const Polygon& polygon)
{
    const std::span<const Point> points = polygon.points();
    if (points.size() < 3)
    {
        return {};
    }
    // From the first corner, so that small pieces far from the origin keep their digits.
    f64 twice = 0.0;
    Point sum;
    Point mean;
    for (usize i = 1; i < points.size(); ++i)
    {
        const Point b = points[i] - points[0];
        mean.x += b.x;
        mean.y += b.y;
        if (i + 1 < points.size())
        {
            const Point c = points[i + 1] - points[0];
            const f64 area = cross(b, c);
            twice += area;
            sum.x += area * (b.x + c.x);
            sum.y += area * (b.y + c.y);
        }
    }
    // The centroid of a sliver is a ratio of two roundings: the mean of its corners is inside it in any case.
    constexpr f64 kSliver = 1e-9;
    const f64 count = static_cast<f64>(points.size());
    const Point offset = std::abs(twice) > kSliver ? Point{sum.x / (3.0 * twice), sum.y / (3.0 * twice)}
                                                   : Point{mean.x / count, mean.y / count};
    return {twice * 0.5, {points[0].x + offset.x, points[0].y + offset.y}};
}

[[nodiscard]] i64 floorDivide(i64 value, i64 divisor) // divisor > 0
{
    return value >= 0 ? value / divisor : -((divisor - 1 - value) / divisor);
}

[[nodiscard]] i64 ceilDivide(i64 value, i64 divisor)
{
    return -floorDivide(-value, divisor);
}

// A texel of a layout while the triangles of its mesh go by.
struct Cell
{
    f32 coverage = 0.0f; // the sum of the pieces
    f32 best = 0.0f;     // the area of the largest piece, or kCenter
    u32 triangle = 0;    // the one the largest piece belongs to: where it begins in the indices of the mesh
    f32 second = 0.0f;   // the weights, in the point that was chosen, of its second and third vertices
    f32 third = 0.0f;
};

// Larger than any piece: the surface is under the center of the texel.
constexpr f32 kCenter = 2.0f;

// A texel that the surface of a mesh touches, in its layout.
struct MeshTexel
{
    u32 triangle = 0;
    f32 second = 0.0f;
    f32 third = 0.0f;
    u16 x = 0;
    u16 coverage = 0;
};

// The same for every node with the mesh.
struct MeshTexels
{
    std::vector<MeshTexel> texels; // by y, then by x
    std::vector<u32> rows;         // where each row of the layout begins in them, and the end of the last one
};

class Rasterizer
{
public:
    explicit Rasterizer(const assets::LightmapLayout& layout)
        : m_width(layout.width), m_cells(usize{layout.width} * layout.height)
    {
    }

    // `triangle` is the number that its texels remember.
    void draw(u32 triangle, const std::array<UnitPoint, 3>& corners)
    {
        m_triangle = triangle;
        m_origin = corners[0];
        m_toB = corners[1] - corners[0];
        m_toC = corners[2] - corners[0];
        m_area = cross(m_toB, m_toC);
        if (m_area == 0)
        {
            return;
        }
        m_sign = m_area > 0 ? 1 : -1;
        m_perArea = 1.0 / static_cast<f64>(m_area);

        const auto [minX, maxX] = std::minmax({corners[0].x, corners[1].x, corners[2].x});
        const auto [minY, maxY] = std::minmax({corners[0].y, corners[1].y, corners[2].y});
        const i64 left = minX / kTexelUnits;
        const i64 right = ceilDivide(maxX, kTexelUnits);
        const i64 top = minY / kTexelUnits;
        const i64 bottom = ceilDivide(maxY, kTexelUnits);
        Polygon rest;
        for (const UnitPoint& corner : corners)
        {
            rest.add(toTexels(corner));
        }
        Polygon row;
        Polygon below;
        for (i64 y = top; y < bottom; ++y)
        {
            if (y + 1 == bottom)
            {
                drawRow(rest, left, right, y);
                break;
            }
            split(rest, &Point::y, static_cast<f64>(y + 1), row, below);
            drawRow(row, left, right, y);
            std::swap(rest, below);
        }
    }

    [[nodiscard]] MeshTexels collect() const
    {
        MeshTexels result;
        const usize height = m_width > 0 ? m_cells.size() / m_width : 0;
        result.texels.reserve(static_cast<usize>(
            std::ranges::count_if(m_cells, [](const Cell& cell) { return cell.best > 0.0f; })));
        result.rows.reserve(height + 1);
        for (usize y = 0; y < height; ++y)
        {
            result.rows.push_back(static_cast<u32>(result.texels.size()));
            for (u32 x = 0; x < m_width; ++x)
            {
                const Cell& cell = m_cells[y * m_width + x];
                if (cell.best > 0.0f)
                {
                    const f32 coverage = std::round(std::min(cell.coverage, 1.0f) * 65535.0f);
                    result.texels.push_back({cell.triangle, cell.second, cell.third, static_cast<u16>(x),
                                             static_cast<u16>(std::max(coverage, 1.0f))});
                }
            }
        }
        result.rows.push_back(static_cast<u32>(result.texels.size()));
        return result;
    }

private:
    // `part` is what the triangle has in the row; `left` and `right` are around the whole triangle.
    void drawRow(const Polygon& part, i64 left, i64 right, i64 y)
    {
        if (part.points().size() < 3)
        {
            return;
        }
        f64 minX = part.points()[0].x;
        f64 maxX = minX;
        for (const Point& point : part.points())
        {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
        }
        i64 x = std::max(left, static_cast<i64>(minX));
        const i64 end = std::min(right, static_cast<i64>(std::ceil(maxX)));
        // Inside a large triangle there is nothing to cut.
        constexpr i64 kFewTexels = 3;
        std::pair<i64, i64> whole{end, end};
        if (end - x > kFewTexels)
        {
            whole = wholeTexels(x, end, y);
        }
        Polygon rest = part;
        Polygon piece;
        Polygon after;
        while (x < end)
        {
            if (x == whole.first && whole.first < whole.second)
            {
                for (; x < whole.second; ++x)
                {
                    addWholeTexel(x, y);
                }
                split(rest, &Point::x, static_cast<f64>(x), piece, after);
                std::swap(rest, after);
                continue;
            }
            if (x + 1 == end)
            {
                addPiece(rest, x, y);
                break;
            }
            split(rest, &Point::x, static_cast<f64>(x + 1), piece, after);
            addPiece(piece, x, y);
            std::swap(rest, after);
            ++x;
        }
    }

    // The weights of the second and of the third vertex in a point, times the area of the triangle and never
    // negative inside it.
    [[nodiscard]] std::pair<i64, i64> weights(const UnitPoint& point) const
    {
        const UnitPoint to = point - m_origin;
        return {m_sign * cross(to, m_toC), m_sign * cross(m_toB, to)};
    }

    // The texels of the row from `left` to `right` whose four corners are inside the triangle: from the first
    // to the second, excluded.
    [[nodiscard]] std::pair<i64, i64> wholeTexels(i64 left, i64 right, i64 y) const
    {
        const auto [secondTop, thirdTop] = weights({0, y * kTexelUnits});
        const auto [secondBottom, thirdBottom] = weights({0, (y + 1) * kTexelUnits});
        const i64 area = m_sign * m_area;
        // How much each weight grows from a texel to the next.
        const i64 secondStep = m_sign * kTexelUnits * m_toC.y;
        const i64 thirdStep = -m_sign * kTexelUnits * m_toB.y;
        const std::array<i64, 3> least = {std::min(secondTop, secondBottom), std::min(thirdTop, thirdBottom),
                                          area - std::max(secondTop + thirdTop, secondBottom + thirdBottom)};
        const std::array<i64, 3> steps = {secondStep, thirdStep, -secondStep - thirdStep};
        for (usize i = 0; i < steps.size(); ++i)
        {
            if (steps[i] > 0)
            {
                left = std::max(left, ceilDivide(-least[i], steps[i]));
            }
            else if (steps[i] < 0)
            {
                right = std::min(right, floorDivide(least[i], -steps[i]));
            }
            else if (least[i] < 0)
            {
                return {right, right};
            }
        }
        return {left, std::max(left, right)};
    }

    [[nodiscard]] Cell& cell(i64 x, i64 y)
    {
        return m_cells[static_cast<usize>(y) * m_width + static_cast<usize>(x)];
    }

    // True when the surface is under the center of the texel, which then takes it from there.
    bool takeCenter(Cell& cell, i64 x, i64 y) const
    {
        const auto [second, third] =
            weights({x * kTexelUnits + kTexelUnits / 2, y * kTexelUnits + kTexelUnits / 2});
        if (second < 0 || third < 0 || second + third > m_sign * m_area)
        {
            return false;
        }
        if (cell.best < kCenter)
        {
            const f64 perArea = static_cast<f64>(m_sign) * m_perArea;
            cell.best = kCenter;
            cell.triangle = m_triangle;
            cell.second = static_cast<f32>(static_cast<f64>(second) * perArea);
            cell.third = static_cast<f32>(static_cast<f64>(third) * perArea);
        }
        return true;
    }

    void addWholeTexel(i64 x, i64 y)
    {
        Cell& texel = cell(x, y);
        texel.coverage += 1.0f;
        takeCenter(texel, x, y);
    }

    void addPiece(const Polygon& polygon, i64 x, i64 y)
    {
        const Piece piece = measure(polygon);
        const f32 area = static_cast<f32>(piece.area * static_cast<f64>(m_sign));
        if (!(area > 0.0f))
        {
            return;
        }
        Cell& texel = cell(x, y);
        texel.coverage += area;
        if (takeCenter(texel, x, y) || area <= texel.best)
        {
            return;
        }
        // The same weights as above, which rounding can take a little out of the triangle.
        const Point to = piece.centroid - toTexels(m_origin);
        constexpr f64 kUnits = static_cast<f64>(kTexelUnits);
        const f64 perArea = m_perArea * kUnits * kUnits;
        const f64 second = std::clamp(cross(to, toTexels(m_toC)) * perArea, 0.0, 1.0);
        const f64 third = std::clamp(cross(toTexels(m_toB), to) * perArea, 0.0, 1.0 - second);
        texel.best = area;
        texel.triangle = m_triangle;
        texel.second = static_cast<f32>(second);
        texel.third = static_cast<f32>(third);
    }

    u32 m_width;
    std::vector<Cell> m_cells;
    // The triangle being drawn.
    u32 m_triangle = 0;
    UnitPoint m_origin; // its first vertex, and the way from there to the others
    UnitPoint m_toB;
    UnitPoint m_toC;
    i64 m_area = 0; // twice the area, negative when the corners turn the other way
    i64 m_sign = 1; // of the area
    f64 m_perArea = 0.0;
};

[[nodiscard]] Vec3 positionOf(const assets::SceneMesh& mesh, u32 vertex)
{
    const std::array<f32, 3>& position = mesh.vertices[vertex].position;
    return {position[0], position[1], position[2]};
}

[[nodiscard]] Vec3 normalOf(const assets::SceneMesh& mesh, u32 vertex)
{
    const std::array<f32, 3>& normal = mesh.vertices[vertex].normal;
    return {normal[0], normal[1], normal[2]};
}

// Perpendicular to the triangle that begins at `first` in the indices, on the side of its front face.
[[nodiscard]] Vec3 faceNormal(const assets::SceneMesh& mesh, u32 first)
{
    const Vec3 origin = positionOf(mesh, mesh.indices[first]);
    return glm::cross(positionOf(mesh, mesh.indices[first + 1]) - origin,
                      positionOf(mesh, mesh.indices[first + 2]) - origin);
}

// Of any length but 0: that of a small triangle is too small to be squared.
[[nodiscard]] Vec3 unit(const Vec3& vector)
{
    const f32 largest = std::max({std::abs(vector.x), std::abs(vector.y), std::abs(vector.z)});
    return glm::normalize(vector / largest);
}

[[nodiscard]] bool isZero(const Vec3& vector)
{
    return vector.x == 0.0f && vector.y == 0.0f && vector.z == 0.0f;
}

[[nodiscard]] MeshTexels rasterize(const assets::SceneMesh& mesh)
{
    KAY_PROFILE_ZONE("Rasterize lightmap layout");
    const assets::LightmapLayout& layout = mesh.lightmap;
    KAY_ASSERT_MSG(layout.uvs.size() == mesh.vertices.size(), "a lightmap layout has one uv for each vertex");
    KAY_ASSERT_MSG(std::max(layout.width, layout.height) <= assets::kMaxLightmapSide,
                   "a lightmap layout is not larger than kMaxLightmapSide");
    Rasterizer rasterizer(layout);
    for (const assets::MeshPart& part : mesh.parts)
    {
        for (u32 first = part.firstIndex; first + 2 < part.firstIndex + part.indexCount; first += 3)
        {
            if (isZero(faceNormal(mesh, first)))
            {
                continue;
            }
            std::array<UnitPoint, 3> corners;
            for (u32 i = 0; i < 3; ++i)
            {
                const std::array<u16, 2>& uv = layout.uvs[mesh.indices[first + i]];
                corners[i] = {i64{2} * uv[0] * layout.width, i64{2} * uv[1] * layout.height};
            }
            rasterizer.draw(first, corners);
        }
    }
    return rasterizer.collect();
}

// A node with a lightmap.
struct Instance
{
    u32 node = 0;
    u32 meshTexels = 0;    // into the list of the meshes that have been rasterized
    std::vector<u32> rows; // where the texels of each of its rows go in the G-buffer
};

void placeTexels(const Instance& instance, const LightmapRegion& region, const assets::SceneAsset& asset,
                 const MeshTexels& meshTexels, std::span<LightmapTexel> texels)
{
    KAY_PROFILE_ZONE("Place lightmap texels");
    const assets::Node& node = asset.nodes[instance.node];
    const assets::SceneMesh& mesh = asset.meshes[node.mesh];
    const math::Mat4 world = math::matrixFromColumns(node.worldTransform);
    // It carries a normal to the same side of the surface, whether the transform mirrors it or not.
    const math::Mat3 toWorldNormal = math::normalMatrix(world);
    for (u32 row = 0; row < instance.rows.size(); ++row)
    {
        u32 place = instance.rows[row];
        for (u32 i = meshTexels.rows[row]; i < meshTexels.rows[row + 1]; ++i)
        {
            const MeshTexel& from = meshTexels.texels[i];
            const std::array<u32, 3> vertices = {mesh.indices[from.triangle], mesh.indices[from.triangle + 1],
                                                 mesh.indices[from.triangle + 2]};
            const std::array<f32, 3> weights = {1.0f - from.second - from.third, from.second, from.third};
            Vec3 position{0.0f};
            Vec3 normal{0.0f};
            for (usize corner = 0; corner < vertices.size(); ++corner)
            {
                position += positionOf(mesh, vertices[corner]) * weights[corner];
                normal += normalOf(mesh, vertices[corner]) * weights[corner];
            }
            const Vec3 geometricNormal = toWorldNormal * faceNormal(mesh, from.triangle);
            normal = toWorldNormal * normal;

            LightmapTexel& texel = texels[place++];
            texel.position = Vec3(world * math::Vec4(position, 1.0f));
            texel.node = instance.node;
            texel.geometricNormal = packNormal(geometricNormal);
            // Opposite normals at the vertices can leave none between them.
            texel.normal = isZero(normal) ? texel.geometricNormal : packNormal(normal);
            texel.page = static_cast<u16>(region.page);
            texel.x = static_cast<u16>(region.x + from.x);
            texel.y = static_cast<u16>(region.y + row);
            texel.coverage = from.coverage;
        }
    }
}

// Calls `function` with every index from 0 to the size of `costs`, on all the threads of `jobs`: the most
// expensive first, and each thread takes the next one when it has finished, so that they end together.
void forEachByCost(std::span<const u64> costs, JobSystem* jobs,
                   const std::function<void(u32 index)>& function)
{
    std::vector<u32> order(costs.size());
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::stable_sort(order, std::greater{}, [&costs](u32 index) { return costs[index]; });
    std::atomic<u32> next = 0;
    const auto work = [&](u32, u32, u32)
    {
        for (u32 i = next.fetch_add(1); i < order.size(); i = next.fetch_add(1))
        {
            function(order[i]);
        }
    };
    if (jobs != nullptr)
    {
        jobs->parallelFor(jobs->threadCount(), 1, work);
    }
    else
    {
        work(0, 1, 0);
    }
}

} // namespace

PackedNormal packNormal(const Vec3& normal)
{
    KAY_ASSERT_MSG(!isZero(normal), "packNormal: a normal has a direction");
    const Vec3 direction = unit(normal);
    const Vec3 folded = direction / (std::abs(direction.x) + std::abs(direction.y) + std::abs(direction.z));
    f32 x = folded.x;
    f32 y = folded.y;
    if (folded.z < 0.0f)
    {
        x = (1.0f - std::abs(folded.y)) * (folded.x >= 0.0f ? 1.0f : -1.0f);
        y = (1.0f - std::abs(folded.x)) * (folded.y >= 0.0f ? 1.0f : -1.0f);
    }
    return {static_cast<i16>(std::round(x * 32767.0f)), static_cast<i16>(std::round(y * 32767.0f))};
}

Vec3 unpackNormal(PackedNormal packed)
{
    const f32 x = static_cast<f32>(packed.x) / 32767.0f;
    const f32 y = static_cast<f32>(packed.y) / 32767.0f;
    Vec3 normal(x, y, 1.0f - std::abs(x) - std::abs(y));
    if (normal.z < 0.0f)
    {
        normal.x = (1.0f - std::abs(y)) * (x >= 0.0f ? 1.0f : -1.0f);
        normal.y = (1.0f - std::abs(x)) * (y >= 0.0f ? 1.0f : -1.0f);
    }
    return glm::normalize(normal);
}

LightmapGBuffer buildLightmapGBuffer(const LightmapAtlas& atlas, const assets::SceneAsset& asset,
                                     JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Build lightmap G-buffer");
    KAY_ASSERT_MSG(atlas.regions.size() == asset.nodes.size(),
                   "buildLightmapGBuffer: the atlas is not the one of the asset");
    KAY_ASSERT_MSG(atlas.pages.size() <= 65536, "buildLightmapGBuffer: too many pages");

    // Every node with the same mesh has the same texels in its region: a mesh is rasterized once.
    std::vector<Instance> instances;
    std::vector<u32> meshes;
    std::vector<u32> meshPlaces(asset.meshes.size(), assets::kNoIndex); // of each mesh in `meshes`
    for (u32 i = 0; i < asset.nodes.size(); ++i)
    {
        const assets::Node& node = asset.nodes[i];
        const LightmapRegion& region = atlas.regions[i];
        if (!region.isValid())
        {
            continue;
        }
        const assets::LightmapLayout& layout = asset.meshes[node.mesh].lightmap;
        KAY_ASSERT_MSG(region.width == layout.width && region.height == layout.height,
                       "buildLightmapGBuffer: a region is as large as the layout of its mesh");
        const f32 determinant = glm::determinant(math::Mat3(math::matrixFromColumns(node.worldTransform)));
        if (determinant == 0.0f || !std::isfinite(determinant))
        {
            logWarn("Node {} ('{}') has no lightmap: its transform leaves it no volume", i, node.name);
            continue;
        }
        u32& place = meshPlaces[node.mesh];
        if (place == assets::kNoIndex)
        {
            place = static_cast<u32>(meshes.size());
            meshes.push_back(node.mesh);
        }
        instances.push_back({i, place, std::vector<u32>(layout.height)});
    }

    std::vector<u64> costs;
    for (const u32 index : meshes)
    {
        const assets::SceneMesh& mesh = asset.meshes[index];
        costs.push_back(u64{mesh.lightmap.width} * mesh.lightmap.height + mesh.indices.size());
    }
    std::vector<MeshTexels> meshTexels(meshes.size());
    forEachByCost(costs, jobs, [&](u32 i) { meshTexels[i] = rasterize(asset.meshes[meshes[i]]); });

    // The place of each row of each node: in a row of a page the regions go from left to right.
    std::ranges::sort(
        instances, {}, [&atlas](const Instance& instance)
        { return std::pair(atlas.regions[instance.node].page, atlas.regions[instance.node].x); });
    LightmapGBuffer result;
    result.pages.resize(atlas.pages.size());
    u32 total = 0;
    usize first = 0;
    for (u32 page = 0; page < atlas.pages.size(); ++page)
    {
        usize end = first;
        while (end < instances.size() && atlas.regions[instances[end].node].page == page)
        {
            ++end;
        }
        const std::span<Instance> onPage = std::span(instances).subspan(first, end - first);
        std::vector<u32> rows(atlas.pages[page].height,
                              0); // how many texels, and then where the next one goes
        for (const Instance& instance : onPage)
        {
            const std::vector<u32>& from = meshTexels[instance.meshTexels].rows;
            for (usize row = 0; row < instance.rows.size(); ++row)
            {
                rows[atlas.regions[instance.node].y + row] += from[row + 1] - from[row];
            }
        }
        result.pages[page].first = total;
        for (u32& row : rows)
        {
            total += std::exchange(row, total);
        }
        result.pages[page].count = total - result.pages[page].first;
        for (Instance& instance : onPage)
        {
            const std::vector<u32>& from = meshTexels[instance.meshTexels].rows;
            for (usize row = 0; row < instance.rows.size(); ++row)
            {
                u32& next = rows[atlas.regions[instance.node].y + row];
                instance.rows[row] = next;
                next += from[row + 1] - from[row];
            }
        }
        first = end;
    }

    result.texels.resize(total);
    costs.clear();
    for (const Instance& instance : instances)
    {
        costs.push_back(meshTexels[instance.meshTexels].texels.size());
    }
    forEachByCost(costs, jobs,
                  [&](u32 i)
                  {
                      const Instance& instance = instances[i];
                      placeTexels(instance, atlas.regions[instance.node], asset,
                                  meshTexels[instance.meshTexels], result.texels);
                  });
    return result;
}

} // namespace kay::bake
