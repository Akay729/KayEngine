// SPDX-License-Identifier: MIT
// The filter that looks at the texels of a page by where they are in the world: what it takes away, and what
// it must leave.
#include <cmath>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "kay/bake/LightmapFilter.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/bake/LightmapImage.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::f64;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::bake::LightmapFilter;
using kay::bake::LightmapImage;
using kay::bake::LightmapTexel;
using kay::bake::TexelLight;
using kay::math::Vec3;

namespace
{

constexpr f32 kTexelSize = 0.05f;
constexpr u32 kWidth = 96;
constexpr u32 kHeight = 48;

// A page whose charts are as narrow as the boards of a door, two texels: on the page they are far from each
// other, in the world they touch, and make a wall.
struct Boards
{
    std::vector<LightmapTexel> texels;
    std::vector<TexelLight> light;

    // A wall of `columns` x `rows` texels at the depth `z`, with its front toward `normal`. Its first board
    // is at `x` on the page.
    void addWall(u32 x, u32 columns, u32 rows, f32 z, const Vec3& normal, f32 lux, u32 node)
    {
        for (u32 column = 0; column < columns; ++column)
        {
            for (u32 row = 0; row < rows; ++row)
            {
                LightmapTexel& texel = texels.emplace_back();
                texel.position =
                    Vec3(static_cast<f32>(column) + 0.5f, static_cast<f32>(row) + 0.5f, 0.0f) * kTexelSize;
                texel.position.z = z;
                texel.normal = kay::bake::packNormal(normal);
                texel.geometricNormal = texel.normal;
                texel.x = static_cast<u16>(x + column / 2 * 4 + column % 2);
                texel.y = static_cast<u16>(row);
                texel.coverage = 65535;
                texel.node = node;
                TexelLight& value = light.emplace_back();
                value.indirect = Vec3(lux);
                value.indirectDirection = normal * 0.5f;
            }
        }
    }
    [[nodiscard]] LightmapImage image() const
    {
        return kay::bake::buildLightmapImage({kWidth, kHeight}, texels, light);
    }
    [[nodiscard]] LightmapFilter filter(kay::JobSystem* jobs = nullptr) const
    {
        return LightmapFilter({kWidth, kHeight}, texels, kTexelSize, jobs);
    }
    [[nodiscard]] static f32 luxOf(const LightmapImage& image, const LightmapTexel& texel)
    {
        return image.light[image.indexOf(texel)].y;
    }
    [[nodiscard]] f64 sum(const LightmapImage& image) const
    {
        f64 total = 0.0;
        for (const LightmapTexel& texel : texels)
        {
            total += f64{luxOf(image, texel)};
        }
        return total;
    }
};

// Numbers from 0 to 1, always the same.
class Random
{
public:
    [[nodiscard]] f32 next()
    {
        m_state = m_state * 747796405u + 2891336453u;
        return (static_cast<f32>(m_state >> 8u) + 0.5f) / 16777216.0f;
    }

private:
    u32 m_state = 1;
};

} // namespace

TEST_CASE("bake::LightmapFilter: a firefly gives its light to the texels around it")
{
    Boards boards;
    boards.addWall(0, 24, 24, 0.0f, Vec3(0.0f, 0.0f, 1.0f), 1.0f, 0);
    boards.addWall(50, 20, 24, -0.1f, Vec3(0.0f, 0.0f, -1.0f), 1.0f, 0); // the other side of it
    constexpr usize kFirefly = 12 * 24 + 12;
    constexpr usize kCorner = 0; // where the neighbors are fewer
    boards.light[kFirefly].indirect = Vec3(40.0f);
    boards.light[kFirefly].indirectDirection = Vec3(1.0f, 0.0f, 0.0f);
    boards.light[kCorner].indirect = Vec3(9.0f);
    LightmapImage image = boards.image();
    const f64 before = boards.sum(image);
    boards.filter().spreadFireflies(image);

    CHECK(Boards::luxOf(image, boards.texels[kFirefly]) < 2.5f);
    CHECK(Boards::luxOf(image, boards.texels[kCorner]) < 2.5f);
    CHECK(boards.sum(image) == doctest::Approx(before).epsilon(1e-5));
    const LightmapTexel& beside = boards.texels[kFirefly + 1];
    CHECK(Boards::luxOf(image, beside) > 1.2f);
    CHECK(image.direction[image.indexOf(beside)].x > 0.1f); // the light comes with its direction
    for (usize i = 24 * 24; i < boards.texels.size(); ++i)
    {
        REQUIRE(Boards::luxOf(image, boards.texels[i]) == 1.0f); // nothing goes through the wall
    }
}

TEST_CASE("bake::LightmapFilter: a light that really changes is no firefly")
{
    // As near a lamp: 400 lux in the middle, and half as many every two texels.
    Boards boards;
    boards.addWall(0, 24, 24, 0.0f, Vec3(0.0f, 0.0f, 1.0f), 0.0f, 0);
    for (usize i = 0; i < boards.texels.size(); ++i)
    {
        const f32 distance = glm::distance(boards.texels[i].position, boards.texels[12 * 24 + 12].position);
        boards.light[i].indirect = Vec3(400.0f * std::exp2(-distance / (2.0f * kTexelSize)));
    }
    LightmapImage image = boards.image();
    const LightmapImage before = image;
    boards.filter().spreadFireflies(image);
    CHECK((image.light == before.light));
}

TEST_CASE("bake::LightmapFilter: the noise of narrow charts goes, and an edge stays")
{
    // On the left half of the wall ten times the light of the right half.
    Boards boards;
    boards.addWall(0, 24, 40, 0.0f, Vec3(0.0f, 0.0f, 1.0f), 1.0f, 0);
    boards.addWall(50, 20, 40, -0.1f, Vec3(0.0f, 0.0f, -1.0f), 30.0f, 0);
    std::vector<f32> clean;
    Random random;
    f64 noise = 0.0;
    for (usize i = 0; i < boards.texels.size(); ++i)
    {
        const bool isWall = i < usize{24} * 40;
        const f32 lux = !isWall ? 30.0f : i < usize{12} * 40 ? 10.0f : 1.0f;
        const f32 part = 0.4f * (random.next() + random.next() - 1.0f); // the median error is 12%
        clean.push_back(lux);
        boards.light[i].indirect = Vec3(lux * (1.0f + part));
        noise += std::abs(f64{part}) / static_cast<f64>(boards.texels.size());
    }
    LightmapImage image = boards.image();
    boards.filter().smooth(image);
    f64 error = 0.0;
    f64 worst = 0.0;
    for (usize i = 0; i < boards.texels.size(); ++i)
    {
        const f64 part = std::abs(f64{Boards::luxOf(image, boards.texels[i])} / f64{clean[i]} - 1.0);
        error += part / static_cast<f64>(boards.texels.size());
        worst = std::max(worst, part);
    }
    MESSAGE("the noise goes from " << 100.0 * noise << "% to " << 100.0 * error << "%, at worst "
                                   << 100.0 * worst << "%");
    CHECK(error < noise / 5.0);
    CHECK(worst < 0.15); // also beside the edge, and at the corners
    CHECK(image.direction[image.indexOf(boards.texels[500])].z == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("bake::LightmapFilter: a chart without light takes that of its object")
{
    Boards boards;
    boards.addWall(0, 24, 24, 0.0f, Vec3(0.0f, 0.0f, 1.0f), 4.0f, 7);
    boards.addWall(50, 20, 24, -0.01f, Vec3(0.0f, 0.0f, 1.0f), 90.0f, 8); // another object, just behind
    const auto board = [&](usize column)
    {
        return column * 24 + 10;
    }; // a texel of it
    for (usize column = 0; column < 24; ++column)
    {
        for (usize row = 0; row < 24; ++row)
        {
            TexelLight& light = boards.light[column * 24 + row];
            if (column == 6 || column == 7) // a whole board
            {
                light.insideFraction = 1.0f;
            }
            else if (column == 12) // half of one
            {
                light.insideFraction = 1.0f;
            }
            else if (column >= 16) // all the boards from here on
            {
                light.indirect = Vec3(0.0f);
            }
        }
    }
    LightmapImage image = boards.image();
    boards.filter().lightDarkCharts(image);
    const auto lux = [&](usize column)
    {
        return Boards::luxOf(image, boards.texels[board(column)]);
    };
    const auto state = [&](usize column)
    {
        return image.states[image.indexOf(boards.texels[board(column)])];
    };
    CHECK(lux(6) == doctest::Approx(4.0f));
    CHECK(lux(7) == doctest::Approx(4.0f));
    CHECK((state(6) == kay::bake::TexelState::Lit));
    CHECK((state(12) == kay::bake::TexelState::Hidden)); // for fillLightmap
    CHECK(lux(16) == doctest::Approx(4.0f));             // beside the last that is lit
    CHECK((state(20) == kay::bake::TexelState::Dark));   // far from it
    CHECK(lux(20) == 0.0f);
}

TEST_CASE("bake::LightmapFilter: the result is the same with any number of threads")
{
    Boards boards;
    boards.addWall(0, 40, 40, 0.0f, Vec3(0.0f, 0.0f, 1.0f), 1.0f, 0);
    Random random;
    for (usize i = 0; i < boards.light.size(); ++i)
    {
        TexelLight& light = boards.light[i];
        light.indirect = Vec3(random.next(), random.next(), random.next()) * (i % 97 == 0 ? 50.0f : 1.0f);
        light.insideFraction = i / 80 == 3 ? 1.0f : 0.0f;
    }
    std::vector<LightmapImage> images;
    for (const u32 threads : {0u, 1u, 4u})
    {
        std::optional<kay::JobSystem> jobs;
        if (threads > 0)
        {
            kay::JobSystemDesc desc;
            desc.threadCount = threads;
            jobs = kay::JobSystem::create(desc);
            REQUIRE(jobs.has_value());
        }
        LightmapImage& image = images.emplace_back(boards.image());
        const LightmapFilter filter = boards.filter(jobs ? &*jobs : nullptr);
        filter.spreadFireflies(image);
        filter.smooth(image);
        filter.lightDarkCharts(image);
    }
    for (usize i = 1; i < images.size(); ++i)
    {
        CHECK((images[i].light == images[0].light));
        CHECK((images[i].direction == images[0].direction));
        CHECK((images[i].states == images[0].states));
    }
}
