// SPDX-License-Identifier: MIT
// The antialiasing of the finished image that recognizes the shape of the edges (RenderSettings::antiAliasing
// = AntiAliasing::Smaa): the passes of render::SmaaPass on images made by the test. The first one marks the
// edges and nothing else; after the last one the image is closer to what an infinite number of samples would
// show, and it has not changed away from the edges. Its place in the frame is in RendererTests.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "EdgeImages.h"
#include "TonemapReference.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/SmaaPass.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::f64;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::SmaaPass;
using kay::render::SmaaQuality;
using kay::render::SmaaSettings;
using kay::render::SmaaTargets;
using kay::tests::tonemap::srgbToLinear;
namespace edges = kay::tests::edges;

struct SmaaFixture : edges::FilterFixture
{
    std::optional<SmaaPass> pass;

    SmaaFixture()
    {
        kay::render::SmaaPassDesc desc;
        desc.shaderPath = std::filesystem::path(KAY_SHADER_DIR) / "smaa.spv";
        const std::optional<std::vector<std::byte>> shader = kay::readBinaryFile(desc.shaderPath);
        REQUIRE(shader.has_value());
        desc.shader = *shader;
        desc.outputFormats[0] = kay::rhi::Format::Rgba8Srgb;
        desc.extraUsage = kay::rhi::TextureUsage::CopySource;
        pass = SmaaPass::create(*device, desc);
        REQUIRE(pass.has_value());
    }

    // `edgeTexels` gets the bytes of SmaaTargets::edges, two for each pixel.
    [[nodiscard]] edges::Gray smooth(const edges::Gray& image, SmaaQuality quality,
                                     std::vector<bool>& changed, std::vector<std::byte>* edgeTexels = nullptr)
    {
        SmaaTargets targets;
        return run(
            image,
            [&](RenderGraph& graph, GraphTexture source, GraphTexture target)
            {
                constexpr kay::platform::Extent2D kExtent{edges::kSize, edges::kSize};
                targets = pass->addWeightPasses(graph, source, kExtent, SmaaSettings{quality});
                pass->addBlendPass(graph, source, targets, kExtent, target);
            },
            &changed,
            [&](const RenderGraph& graph)
            {
                if (edgeTexels != nullptr)
                {
                    std::optional<std::vector<std::byte>> bytes =
                        device->readTexture(graph.texture(targets.edges), 0);
                    REQUIRE(bytes.has_value());
                    *edgeTexels = std::move(*bytes);
                }
            });
    }
};

} // namespace

TEST_CASE("render::SmaaPass: the first pass marks the sides where the image changes")
{
    SmaaFixture fixture;
    // A bright rectangle, whose sides lie between two pixels.
    constexpr u32 kLeft = 40;
    constexpr u32 kRight = 90;
    constexpr u32 kTop = 30;
    constexpr u32 kBottom = 77;
    const auto isInside = [](u32 x, u32 y)
    {
        return x >= kLeft && x < kRight && y >= kTop && y < kBottom;
    };
    const edges::Gray image =
        edges::imageOf([&](u32 x, u32 y) { return isInside(x, y) ? edges::kBright : edges::kDark; });
    // With each quality, how many pixels of a side the search for its end goes through.
    constexpr std::array<u32, 4> kSearched = {8, 16, 32, 64};
    for (const SmaaQuality quality : kay::render::kSmaaQualities)
    {
        CAPTURE(toString(quality));
        const u32 searched = kSearched.at(static_cast<usize>(quality));
        std::vector<bool> changed;
        std::vector<std::byte> texels;
        static_cast<void>(fixture.smooth(image, quality, changed, &texels));
        REQUIRE(texels.size() == image.size() * 2);
        u32 wrong = 0;
        for (u32 y = 0; y < edges::kSize; ++y)
        {
            for (u32 x = 0; x < edges::kSize; ++x)
            {
                const usize i = (usize{y} * edges::kSize + x) * 2;
                const bool left = x > 0 && isInside(x, y) != isInside(x - 1, y);
                const bool above = y > 0 && isInside(x, y) != isInside(x, y - 1);
                wrong += texels[i] == std::byte{left ? u8{255} : u8{0}} ? 0u : 1u;
                wrong += texels[i + 1] == std::byte{above ? u8{255} : u8{0}} ? 0u : 1u;
            }
        }
        CHECK(wrong == 0u);
        // A straight side has no steps: SMAA only makes its corners rounder, as far as it searches along the
        // side, and on the pixels that touch it.
        u32 far = 0;
        u32 count = 0;
        for (u32 y = 0; y < edges::kSize; ++y)
        {
            for (u32 x = 0; x < edges::kSize; ++x)
            {
                if (!changed[usize{y} * edges::kSize + x])
                {
                    continue;
                }
                const bool touches =
                    isInside(x, y) != isInside(x - 1, y) || isInside(x, y) != isInside(x + 1, y) ||
                    isInside(x, y) != isInside(x, y - 1) || isInside(x, y) != isInside(x, y + 1);
                far += touches ? 0u : 1u;
                ++count;
            }
        }
        CHECK(far == 0u);
        CHECK(count <= 8 * searched); // two ends for each of the four sides
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("render::SmaaPass: the staircase of a slanted edge becomes a ramp and the rest does not change")
{
    SmaaFixture fixture;
    struct Edge
    {
        f64 degrees;
        f64 left; // the most that is left of the error
    };
    for (const auto& [degrees, left] : {Edge{6.0, 0.1}, Edge{20.0, 0.3}, Edge{70.0, 0.3}, Edge{84.0, 0.1},
                                        Edge{110.0, 0.3}, Edge{174.0, 0.1}})
    {
        const edges::HalfPlane edge = edges::edgeAt(degrees);
        const edges::Gray jagged = edges::jaggedImage(edge);
        for (const SmaaQuality quality : kay::render::kSmaaQualities)
        {
            CAPTURE(degrees);
            CAPTURE(toString(quality));
            std::vector<bool> changed;
            const edges::Gray smooth = fixture.smooth(jagged, quality, changed);
            const edges::EdgeCheck check = edges::checkEdge(edge, smooth, changed, 1.5);
            CAPTURE(check.jaggedError);
            CAPTURE(check.error);
            CHECK(check.error < left * check.jaggedError);
            CHECK(check.farChanges == 0u);
            CHECK(check.between > edges::kSize / 2);
        }
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("render::SmaaPass: High and Ultra look for the diagonals")
{
    SmaaFixture fixture;
    // At 45 degrees every step is one pixel long. The edge goes through the middle of the sides of the steps:
    // the same staircase is also that of the edges a little to either side.
    edges::HalfPlane edge = edges::edgeAt(45.0);
    edge.c += 0.25 * std::sqrt(2.0);
    const edges::Gray jagged = edges::jaggedImage(edge);
    for (const SmaaQuality quality : kay::render::kSmaaQualities)
    {
        CAPTURE(toString(quality));
        std::vector<bool> changed;
        const edges::Gray smooth = fixture.smooth(jagged, quality, changed);
        const edges::EdgeCheck check = edges::checkEdge(edge, smooth, changed, 1.5);
        CHECK(check.farChanges == 0u);
        if (quality != SmaaQuality::High && quality != SmaaQuality::Ultra)
        {
            CHECK(check.between <= 8u); // only where the edge meets the sides of the image
            continue;
        }
        // The same staircase can be that of an edge through the corners of its steps, on one side or on the
        // other: SMAA takes the middle of the two, a quarter of the light on the dark side and three on the
        // bright one.
        f64 worst = 0.0;
        for (u32 x = edges::kSize / 4; x < edges::kSize * 3 / 4; ++x)
        {
            const auto share = [&](u32 y)
            {
                return (smooth[usize{y} * edges::kSize + x] - edges::kDark) / (edges::kBright - edges::kDark);
            };
            worst = std::max({worst, std::abs(share(edges::kSize - 1 - x) - 0.75),
                              std::abs(share(edges::kSize - 2 - x) - 0.25)});
        }
        CHECK(worst < 0.05);
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("render::SmaaPass: an image without edges stays as it is")
{
    SmaaFixture fixture;
    for (const SmaaQuality quality : kay::render::kSmaaQualities)
    {
        CAPTURE(toString(quality));
        std::vector<bool> changed;
        // A shade that grows by a step of sRGB at every pixel, along the diagonal.
        static_cast<void>(fixture.smooth(
            edges::imageOf([](u32 x, u32 y) { return srgbToLinear((x + y) / 255.0); }), quality, changed));
        CHECK(std::ranges::count(changed, true) == 0);
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}
