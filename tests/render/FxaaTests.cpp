// SPDX-License-Identifier: MIT
// The antialiasing of the finished image (RenderSettings::antiAliasing = AntiAliasing::Fxaa): the pass "FXAA"
// (render::FxaaPass) on images made by the test, which become closer to what an infinite number of samples
// would show and do not change away from the edges. Its place in the frame is in RendererTests.cpp.
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "EdgeImages.h"
#include "TonemapReference.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/render/FxaaPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Texture.h"

namespace
{

using kay::f64;
using kay::u32;
using kay::render::FxaaPass;
using kay::render::FxaaQuality;
using kay::render::FxaaSettings;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::tests::tonemap::srgbToLinear;
namespace edges = kay::tests::edges;

struct FxaaFixture : edges::FilterFixture
{
    std::optional<FxaaPass> pass;

    FxaaFixture()
    {
        kay::render::FxaaPassDesc desc;
        desc.shaderPath = std::filesystem::path(KAY_SHADER_DIR) / "fxaa.spv";
        const std::optional<std::vector<std::byte>> shader = kay::readBinaryFile(desc.shaderPath);
        REQUIRE(shader.has_value());
        desc.shader = *shader;
        desc.outputFormat = kay::rhi::Format::Rgba8Srgb;
        pass = FxaaPass::create(*device, desc);
        REQUIRE(pass.has_value());
    }

    [[nodiscard]] edges::Gray smooth(const edges::Gray& image, FxaaQuality quality,
                                     std::vector<bool>& changed)
    {
        return run(
            image, [&](RenderGraph& graph, GraphTexture source, GraphTexture target)
            { pass->addPass(graph, source, {edges::kSize, edges::kSize}, target, FxaaSettings{quality}); },
            &changed);
    }
};

} // namespace

TEST_CASE("render::FxaaPass: the staircase of a slanted edge becomes a ramp and the rest does not change")
{
    FxaaFixture fixture;
    struct Edge
    {
        f64 degrees;
        // The most that is left of the error. The longer the steps of the staircase the better the pass
        // finds their ends; at 45 degrees they are one pixel long, and it only mixes each with its neighbors.
        f64 left;
    };
    for (const auto& [degrees, left] : {Edge{6.0, 0.1}, Edge{20.0, 0.3}, Edge{45.0, 0.8}, Edge{70.0, 0.3},
                                        Edge{84.0, 0.1}, Edge{110.0, 0.3}, Edge{174.0, 0.1}})
    {
        const edges::HalfPlane edge = edges::edgeAt(degrees);
        const edges::Gray jagged = edges::jaggedImage(edge);
        for (const FxaaQuality quality : kay::render::kFxaaQualities)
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
            if (degrees != 45.0)
            {
                CHECK(check.between > edges::kSize / 2);
            }
        }
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("render::FxaaPass: an image without edges stays as it is")
{
    FxaaFixture fixture;
    for (const FxaaQuality quality : kay::render::kFxaaQualities)
    {
        CAPTURE(toString(quality));
        std::vector<bool> changed;
        // A shade that grows by a step of sRGB at every pixel, along the diagonal.
        static_cast<void>(fixture.smooth(
            edges::imageOf([](u32 x, u32 y) { return srgbToLinear((x + y) / 255.0); }), quality, changed));
        CHECK(std::ranges::count(changed, true) == 0);
        // Black on black with more noise than the dithering makes: the eye does not see it, nor does the
        // pass.
        static_cast<void>(fixture.smooth(
            edges::imageOf([](u32 x, u32 y) { return srgbToLinear((x * 7 + y * 3) % 3 / 255.0); }), quality,
            changed));
        CHECK(std::ranges::count(changed, true) == 0);
    }
    CHECK(fixture.device->validationMessageCount() == 0u);
}
