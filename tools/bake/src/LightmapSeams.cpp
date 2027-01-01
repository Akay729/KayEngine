// SPDX-License-Identifier: MIT
#include "kay/bake/LightmapSeams.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <tuple>
#include <utility>

#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/core/Assert.h"
#include "kay/core/Profile.h"

namespace kay::bake
{

namespace
{

using math::Vec2;
using math::Vec3;
using DVec3 = glm::dvec3;

// The cosine of the angle between two normals of the same point of a surface: 8 degrees, far more than what
// the rounding makes and less than any edge that is meant to be seen.
constexpr f32 kSameNormal = 0.99f;

// How many times the two sides of a seam are compared for each texel of its length.
constexpr f32 kSamplesPerTexel = 2.0f;

// What it costs to move a texel away from its light, where 1 is what a comparison costs that finds the two
// sides different by as much. The smaller, the better the seams close, and the more the texels along them
// stand out from those behind.
constexpr f64 kLitCost = 0.2;
constexpr f64 kOtherCost = 0.005;

// Of the conjugate gradient. It stops earlier when what is left is this part of what there was: small enough
// for the seams in the dark too, since those in the light count thousands of times more.
constexpr u32 kMaxSteps = 200;
constexpr f64 kTolerance = 1e-5;

// An edge of a triangle, from the lower to the higher of the places of its ends.
struct Edge
{
    std::array<u32, 2> places{}; // the vertices in the same position are in the same place
    std::array<u32, 2> vertices{};
};

[[nodiscard]] std::vector<Edge> edgesOf(const assets::SceneMesh& mesh)
{
    std::vector<u32> order(mesh.vertices.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto positionOf = [&mesh](u32 vertex)
    {
        return mesh.vertices[vertex].position;
    };
    std::ranges::sort(order, {}, positionOf);
    std::vector<u32> places(order.size());
    u32 place = 0;
    for (usize i = 1; i < order.size(); ++i)
    {
        place += positionOf(order[i]) != positionOf(order[i - 1]) ? 1u : 0u;
        places[order[i]] = place;
    }

    std::vector<Edge> edges;
    for (const assets::MeshPart& part : mesh.parts)
    {
        for (u32 first = part.firstIndex; first + 2 < part.firstIndex + part.indexCount; first += 3)
        {
            for (u32 i = 0; i < 3; ++i)
            {
                Edge edge;
                edge.vertices = {mesh.indices[first + i], mesh.indices[first + (i + 1) % 3]};
                edge.places = {places[edge.vertices[0]], places[edge.vertices[1]]};
                if (edge.places[0] > edge.places[1])
                {
                    std::swap(edge.places[0], edge.places[1]);
                    std::swap(edge.vertices[0], edge.vertices[1]);
                }
                if (edge.places[0] != edge.places[1])
                {
                    edges.push_back(edge);
                }
            }
        }
    }
    std::ranges::sort(edges, {}, [](const Edge& edge) { return std::tuple(edge.places, edge.vertices); });
    return edges;
}

// True where the surface goes on from one edge to the other without a bend.
[[nodiscard]] bool isSmooth(const assets::SceneMesh& mesh, const Edge& edge, const Edge& other)
{
    for (usize end = 0; end < 2; ++end)
    {
        const std::array<f32, 3>& a = mesh.vertices[edge.vertices[end]].normal;
        const std::array<f32, 3>& b = mesh.vertices[other.vertices[end]].normal;
        if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < kSameNormal)
        {
            return false;
        }
    }
    return true;
}

// Those of a mesh, in texels from the corner of its layout.
[[nodiscard]] std::vector<LightmapSeam> seamsOf(const assets::SceneMesh& mesh)
{
    const assets::LightmapLayout& layout = mesh.lightmap;
    const std::vector<Edge> edges = edgesOf(mesh);
    const Vec2 scale =
        Vec2(static_cast<f32>(layout.width), static_cast<f32>(layout.height)) / static_cast<f32>(0xFFFF);
    const auto sideOf = [&](const Edge& edge)
    {
        const auto at = [&](u32 vertex)
        {
            return Vec2(static_cast<f32>(layout.uvs[vertex][0]), static_cast<f32>(layout.uvs[vertex][1])) *
                   scale;
        };
        return LightmapSeam::Side{at(edge.vertices[0]), at(edge.vertices[1])};
    };
    std::vector<LightmapSeam> seams;
    for (usize i = 0; i < edges.size(); ++i)
    {
        // The next triangle on the same edge where the surface goes on. Almost always there is one at most.
        for (usize j = i + 1; j < edges.size() && edges[j].places == edges[i].places; ++j)
        {
            if (!isSmooth(mesh, edges[i], edges[j]))
            {
                continue;
            }
            const std::array<u32, 2>& a = edges[i].vertices;
            const std::array<u32, 2>& b = edges[j].vertices;
            if (layout.uvs[a[0]] != layout.uvs[b[0]] || layout.uvs[a[1]] != layout.uvs[b[1]])
            {
                seams.push_back({{sideOf(edges[i]), sideOf(edges[j])}});
            }
            break;
        }
    }
    return seams;
}

// What the filter of the GPU reads at a point of a page: four texels, each with its weight.
struct Reading
{
    std::array<u32, 4> texels{};
    std::array<f32, 4> weights{};
};

[[nodiscard]] Reading readingAt(const LightmapImage& image, const Vec2& point)
{
    const Vec2 corner = point - Vec2(0.5f);
    const Vec2 whole = glm::floor(corner);
    const Vec2 part = corner - whole;
    Reading reading;
    for (u32 i = 0; i < 4; ++i)
    {
        const bool isRight = (i & 1u) != 0;
        const bool isBelow = (i & 2u) != 0;
        const f32 x = glm::clamp(whole.x + (isRight ? 1.0f : 0.0f), 0.0f, static_cast<f32>(image.width - 1));
        const f32 y = glm::clamp(whole.y + (isBelow ? 1.0f : 0.0f), 0.0f, static_cast<f32>(image.height - 1));
        reading.texels[i] = static_cast<u32>(y) * image.width + static_cast<u32>(x);
        reading.weights[i] = (isRight ? part.x : 1.0f - part.x) * (isBelow ? part.y : 1.0f - part.y);
    }
    return reading;
}

// Calls `visit` with the two readings of every comparison along a seam, its ends included.
template <typename Visit>
void forEachComparison(const LightmapImage& image, const LightmapSeam& seam, Visit&& visit)
{
    const f32 length = std::max(glm::length(seam.sides[0].to - seam.sides[0].from),
                                glm::length(seam.sides[1].to - seam.sides[1].from));
    const u32 steps = std::max(static_cast<u32>(std::ceil(length * kSamplesPerTexel)), 1u);
    for (u32 i = 0; i <= steps; ++i)
    {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(steps);
        visit(readingAt(image, glm::mix(seam.sides[0].from, seam.sides[0].to, t)),
              readingAt(image, glm::mix(seam.sides[1].from, seam.sides[1].to, t)));
    }
}

// The texels x that make least the sum of the squares of the differences between the two sides, and of the
// changes times their costs: a linear system, symmetric and with few terms in each row.
class SeamSystem
{
public:
    SeamSystem(const LightmapImage& image, std::span<const LightmapSeam> seams)
    {
        std::vector<u32> unknowns(image.states.size(), kNone);
        for (const LightmapSeam& seam : seams)
        {
            forEachComparison(image, seam,
                              [&](const Reading& first, const Reading& second)
                              {
                                  Row& row = m_rows.emplace_back();
                                  for (usize i = 0; i < 8; ++i)
                                  {
                                      const Reading& side = i < 4 ? first : second;
                                      const u32 texel = side.texels[i % 4];
                                      if (unknowns[texel] == kNone)
                                      {
                                          unknowns[texel] = static_cast<u32>(m_texels.size());
                                          m_texels.push_back(texel);
                                          m_costs.push_back(
                                              image.states[texel] == TexelState::Lit ? kLitCost : kOtherCost);
                                      }
                                      row.unknowns[i] = unknowns[texel];
                                      row.weights[i] = i < 4 ? side.weights[i % 4] : -side.weights[i % 4];
                                  }
                              });
        }
        m_diagonal = m_costs;
        for (const Row& row : m_rows)
        {
            for (usize i = 0; i < 8; ++i)
            {
                m_diagonal[row.unknowns[i]] += f64{row.weights[i]} * f64{row.weights[i]};
            }
        }
    }

    // Changes the texels of an image, three numbers each, that are solved apart.
    void solve(std::vector<Vec3>& texels) const
    {
        // By conjugate gradients, for the changes: A d = -(what the differences pull toward).
        const usize count = m_texels.size();
        std::vector<DVec3> change(count, DVec3(0.0));
        std::vector<DVec3> left(count, DVec3(0.0));
        for (const Row& row : m_rows)
        {
            DVec3 difference(0.0);
            for (usize i = 0; i < 8; ++i)
            {
                difference += DVec3(texels[m_texels[row.unknowns[i]]]) * f64{row.weights[i]};
            }
            for (usize i = 0; i < 8; ++i)
            {
                left[row.unknowns[i]] -= difference * f64{row.weights[i]};
            }
        }
        std::vector<DVec3> direction(count);
        std::vector<DVec3> product(count);
        DVec3 size(0.0);
        for (usize i = 0; i < count; ++i)
        {
            direction[i] = left[i] / m_diagonal[i];
            size += left[i] * direction[i];
        }
        const DVec3 enough = size * (kTolerance * kTolerance);
        // Zero where there is nothing to divide by: that number has already arrived.
        const auto ratio = [](const DVec3& a, const DVec3& b)
        {
            return DVec3(b.x > 0.0 ? a.x / b.x : 0.0, b.y > 0.0 ? a.y / b.y : 0.0,
                         b.z > 0.0 ? a.z / b.z : 0.0);
        };
        for (u32 step = 0; step < kMaxSteps && glm::any(glm::greaterThan(size, enough)); ++step)
        {
            multiply(direction, product);
            DVec3 along(0.0);
            for (usize i = 0; i < count; ++i)
            {
                along += direction[i] * product[i];
            }
            const DVec3 length = ratio(size, along);
            DVec3 next(0.0);
            for (usize i = 0; i < count; ++i)
            {
                change[i] += direction[i] * length;
                left[i] -= product[i] * length;
                next += left[i] * left[i] / m_diagonal[i];
            }
            const DVec3 turn = ratio(next, size);
            size = next;
            for (usize i = 0; i < count; ++i)
            {
                direction[i] = left[i] / m_diagonal[i] + direction[i] * turn;
            }
        }
        for (usize i = 0; i < count; ++i)
        {
            texels[m_texels[i]] += Vec3(change[i]);
        }
    }

private:
    static constexpr u32 kNone = ~0u;

    // A comparison: the sum of the texels times their weights is the difference between the two sides.
    struct Row
    {
        std::array<u32, 8> unknowns{};
        std::array<f32, 8> weights{};
    };

    void multiply(const std::vector<DVec3>& vector, std::vector<DVec3>& product) const
    {
        for (usize i = 0; i < vector.size(); ++i)
        {
            product[i] = vector[i] * m_costs[i];
        }
        for (const Row& row : m_rows)
        {
            DVec3 sum(0.0);
            for (usize i = 0; i < 8; ++i)
            {
                sum += vector[row.unknowns[i]] * f64{row.weights[i]};
            }
            for (usize i = 0; i < 8; ++i)
            {
                product[row.unknowns[i]] += sum * f64{row.weights[i]};
            }
        }
    }

    std::vector<Row> m_rows;
    std::vector<u32> m_texels; // of the image, one for each unknown
    std::vector<f64> m_costs;
    std::vector<f64> m_diagonal; // of the matrix
};

} // namespace

std::vector<std::vector<LightmapSeam>> findLightmapSeams(const LightmapAtlas& atlas,
                                                         const assets::SceneAsset& asset)
{
    KAY_PROFILE_ZONE("Find lightmap seams");
    KAY_ASSERT(atlas.regions.size() == asset.nodes.size());
    std::vector<std::vector<LightmapSeam>> pages(atlas.pages.size());
    std::vector<std::vector<LightmapSeam>> meshes(asset.meshes.size());
    std::vector<bool> isKnown(asset.meshes.size(), false);
    for (usize i = 0; i < atlas.regions.size(); ++i)
    {
        const LightmapRegion& region = atlas.regions[i];
        if (!region.isValid())
        {
            continue;
        }
        const u32 mesh = asset.nodes[i].mesh;
        if (!isKnown[mesh])
        {
            isKnown[mesh] = true;
            meshes[mesh] = seamsOf(asset.meshes[mesh]);
        }
        const Vec2 corner(static_cast<f32>(region.x), static_cast<f32>(region.y));
        for (LightmapSeam seam : meshes[mesh])
        {
            for (LightmapSeam::Side& side : seam.sides)
            {
                side.from += corner;
                side.to += corner;
            }
            pages[region.page].push_back(seam);
        }
    }
    return pages;
}

void closeLightmapSeams(LightmapImage& image, std::span<const LightmapSeam> seams)
{
    KAY_PROFILE_ZONE("Close lightmap seams");
    if (seams.empty())
    {
        return;
    }
    const SeamSystem system(image, seams);
    system.solve(image.light);
    system.solve(image.direction);
    // What the sides agree on can be a little outside of what a light can be.
    for (usize i = 0; i < image.light.size(); ++i)
    {
        image.light[i] = glm::max(image.light[i], Vec3(0.0f));
        const f32 length = glm::length(image.direction[i]);
        if (length > 1.0f)
        {
            image.direction[i] /= length;
        }
    }
}

SeamDifference measureLightmapSeams(const LightmapImage& image, std::span<const LightmapSeam> seams)
{
    f64 difference = 0.0;
    f64 light = 0.0;
    usize count = 0;
    for (const LightmapSeam& seam : seams)
    {
        forEachComparison(image, seam,
                          [&](const Reading& first, const Reading& second)
                          {
                              const auto read = [&](const Reading& reading)
                              {
                                  f64 sum = 0.0;
                                  for (usize i = 0; i < 4; ++i)
                                  {
                                      sum += f64{luminance(image.light[reading.texels[i]])} *
                                             f64{reading.weights[i]};
                                  }
                                  return sum;
                              };
                              const f64 a = read(first);
                              const f64 b = read(second);
                              difference += std::abs(a - b);
                              light += 0.5 * (a + b);
                              ++count;
                          });
    }
    SeamDifference result;
    if (count > 0)
    {
        result.average = static_cast<f32>(difference / static_cast<f64>(count));
        result.relative = light > 0.0 ? static_cast<f32>(difference / light) : 0.0f;
    }
    return result;
}

} // namespace kay::bake
