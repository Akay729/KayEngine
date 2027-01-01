// SPDX-License-Identifier: MIT
// A page of the lightmaps as an image: what goes in it, and the light that the texels without one take.
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "kay/bake/LightmapImage.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

using kay::f32;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::bake::LightmapImage;
using kay::bake::LightmapTexel;
using kay::bake::TexelLight;
using kay::bake::TexelState;
using kay::math::Vec3;

namespace
{

// A page drawn with letters, a row for each line: '.' no surface, '#' a hidden texel, a digit a texel with as
// many lux, from above, which `litPaths` paths have found: 0 is one that no path has given a light.
struct Page
{
    u32 width = 0;
    u32 height = 0;
    std::vector<LightmapTexel> texels;
    std::vector<TexelLight> light;

    explicit Page(const std::vector<std::string_view>& rows, u32 litPaths = 1000)
        : width(static_cast<u32>(rows.front().size())), height(static_cast<u32>(rows.size()))
    {
        for (u32 y = 0; y < height; ++y)
        {
            for (u32 x = 0; x < width; ++x)
            {
                const char letter = rows[y][x];
                if (letter == '.')
                {
                    continue;
                }
                LightmapTexel& texel = texels.emplace_back();
                texel.x = static_cast<u16>(x);
                texel.y = static_cast<u16>(y);
                TexelLight& value = light.emplace_back();
                // The light of a hidden texel is there, and wrong.
                value.insideFraction = letter == '#' ? 0.9f : 0.1f;
                value.indirect = Vec3(letter == '#' ? 1000.0f : static_cast<f32>(letter - '0'));
                value.indirectDirection = Vec3(0.0f, 1.0f, 0.0f);
                value.litPaths = letter == '0' ? 0 : litPaths;
            }
        }
    }
    [[nodiscard]] LightmapImage image() const
    {
        return kay::bake::buildLightmapImage({width, height}, texels, light);
    }
};

[[nodiscard]] f32 luxAt(const LightmapImage& image, u32 x, u32 y)
{
    return image.light[usize{y} * image.width + x].y;
}

} // namespace

TEST_CASE("bake::LightmapImage: a page has the light of its texels")
{
    const Page page({"12..", ".#3."});
    const LightmapImage image = page.image();
    REQUIRE(image.light.size() == 8u);
    CHECK(luxAt(image, 0, 0) == 1.0f);
    CHECK(luxAt(image, 1, 0) == 2.0f);
    CHECK(luxAt(image, 2, 1) == 3.0f);
    CHECK(image.direction[0].y == 1.0f);
    CHECK((image.states[0] == TexelState::Lit));
    // Nothing where there is no surface, nor where nobody can look.
    CHECK((image.states[2] == TexelState::Free));
    CHECK(luxAt(image, 2, 0) == 0.0f);
    CHECK((image.states[5] == TexelState::Hidden));
    CHECK(luxAt(image, 1, 1) == 0.0f);
}

TEST_CASE("bake::LightmapImage: the light of the lamps adds to the rest, with its direction")
{
    Page page({"1#0"});
    for (TexelLight& light : page.light)
    {
        light.direct = Vec3(3.0f);
        light.directDirection = Vec3(1.0f, 0.0f, 0.0f);
    }
    LightmapImage image = page.image();
    kay::bake::addDirectLight(image, page.texels, page.light);
    // Three parts out of four come from the lamps.
    CHECK(luxAt(image, 0, 0) == 4.0f);
    CHECK(image.direction[0].x == doctest::Approx(0.75f));
    CHECK(image.direction[0].y == doctest::Approx(0.25f));
    // A hidden texel stays without, and one with nothing else has that of the lamps.
    CHECK(luxAt(image, 1, 0) == 0.0f);
    CHECK(luxAt(image, 2, 0) == 3.0f);
    CHECK(image.direction[2].x == doctest::Approx(1.0f));
}

TEST_CASE("bake::LightmapImage: a hidden texel takes the light of its own chart")
{
    // Two charts: in the one on the left only the first texels are lit, and the other is closer to the last.
    const Page page({"2###.8", "2###.8"});
    LightmapImage image = page.image();
    kay::bake::fillLightmap(image);
    for (u32 x = 0; x < 4; ++x)
    {
        CAPTURE(x);
        CHECK(luxAt(image, x, 0) == 2.0f);
        CHECK(image.direction[x].y == 1.0f);
    }
    // The texel between the two has something of both.
    CHECK(luxAt(image, 4, 0) == 5.0f);
    CHECK(luxAt(image, 5, 1) == 8.0f);
}

TEST_CASE("bake::LightmapImage: the free texels near a chart take its light")
{
    const Page page({"4.........", "4........."});
    LightmapImage image = page.image();
    kay::bake::fillLightmap(image);
    for (u32 x = 0; x < image.width; ++x)
    {
        CAPTURE(x);
        CHECK(luxAt(image, x, 1) == (x <= kay::bake::kLightmapFillReach ? 4.0f : 0.0f));
    }
}

TEST_CASE("bake::LightmapImage: a chart that nobody can see is black")
{
    const Page page({"###......7", "###......7"});
    LightmapImage image = page.image();
    kay::bake::fillLightmap(image);
    CHECK(luxAt(image, 0, 0) == 0.0f);
    CHECK(luxAt(image, 2, 1) == 0.0f);
    CHECK(luxAt(image, 8, 0) == 7.0f);
}

TEST_CASE("bake::LightmapImage: where no light comes, only the edge takes that of the texels beside it")
{
    // A floor that goes on under a wall, two texels thick, into a room without lamps; and another chart.
    const Page page({"600000000000.9", "6##000000000.9"});
    LightmapImage image = page.image();
    CHECK((image.states[1] == TexelState::Dark));
    CHECK((image.states[15] == TexelState::Hidden));
    kay::bake::fillLightmap(image);
    for (u32 x = 0; x < 12; ++x)
    {
        CAPTURE(x);
        CHECK(luxAt(image, x, 0) == (x <= kay::bake::kLightmapFillReach ? 6.0f : 0.0f));
    }
    CHECK(luxAt(image, 1, 1) == 6.0f);
    // Between the black floor and the other chart there is something of both, and nothing on the floor.
    CHECK(luxAt(image, 12, 0) == 4.5f);
    CHECK(luxAt(image, 11, 1) == 0.0f);
}

TEST_CASE("bake::LightmapImage: a texel whose light was missed by chance counts as black")
{
    // The same page, which hardly any path has given a light, then nearly all.
    const std::vector<std::string_view> rows = {"900000000.0", "006000000.0", "00#000000.0"};
    const LightmapImage seldom = Page(rows, 2).image();
    // All those within reach of one with a light: the black is part of the average.
    for (u32 x = 0; x < 9; ++x)
    {
        CAPTURE(x);
        const bool isNear = x <= 2 + kay::bake::kLightmapFillReach;
        CHECK((seldom.states[x] == (isNear ? TexelState::Lit : TexelState::Dark)));
        CHECK(luxAt(seldom, x, 0) == (x == 0 ? 9.0f : 0.0f));
        // Where the light would have come from is what the others say.
        CHECK(seldom.direction[x].y == doctest::Approx(isNear ? 1.0f : 0.0f));
    }
    CHECK((seldom.states[24] == TexelState::Hidden));
    // Another chart, as near as it is, says nothing.
    CHECK((seldom.states[10] == TexelState::Dark));

    const LightmapImage often = Page(rows, 1000).image();
    for (u32 x = 1; x < 9; ++x)
    {
        CAPTURE(x);
        CHECK((often.states[x] == TexelState::Dark));
    }
}

TEST_CASE("bake::LightmapImage: the shadow of a lamp in the open is black up to its edge")
{
    // No path finds a light: there is only what comes straight from the lamp, on the first three texels.
    Page page({"00000000"});
    for (usize i = 0; i < 3; ++i)
    {
        page.light[i].direct = Vec3(5.0f);
    }
    LightmapImage image = page.image();
    kay::bake::addDirectLight(image, page.texels, page.light);
    kay::bake::fillLightmap(image);
    for (u32 x = 0; x < image.width; ++x)
    {
        CAPTURE(x);
        CHECK(luxAt(image, x, 0) == (x < 3 ? 5.0f : 0.0f));
    }
}

TEST_CASE("bake::findCharts: the texels that touch, also by a corner, are one chart")
{
    const Page page({"12..5", "..3..", "#....", "0...7"});
    const kay::bake::LightmapCharts charts = kay::bake::findCharts(page.image());
    CHECK(charts.count == 4u);
    CHECK(charts.texels[0] == charts.texels[1]);
    CHECK(charts.texels[0] == charts.texels[7]);
    CHECK(charts.texels[4] != charts.texels[0]);
    CHECK(charts.texels[10] == charts.texels[15]); // hidden and dark ones count too
    CHECK(charts.texels[10] != charts.texels[19]);
    CHECK(charts.texels[2] == kay::bake::LightmapCharts::kNone);
}

TEST_CASE("bake::LightmapImage: to fill a page twice changes nothing")
{
    const Page page({"1##.5...", "##3.5#..", "000000##", "9#......"});
    LightmapImage once = page.image();
    kay::bake::fillLightmap(once);
    LightmapImage twice = once;
    kay::bake::fillLightmap(twice);
    CHECK((once.light == twice.light));
    CHECK((once.direction == twice.direction));
}
