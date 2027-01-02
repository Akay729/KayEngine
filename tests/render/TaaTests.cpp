// SPDX-License-Identifier: MIT
// The temporal antialiasing (render::TaaPass), on the scene of UpscalerFixture.h.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

#include "UpscalerFixture.h"
#include "doctest/doctest.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TaaPass.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::render::AntiAliasing;
using kay::render::ExposureMode;
using kay::render::FrameResult;
using kay::render::GBufferView;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::Renderer;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
using kay::render::RenderView;
using kay::render::TexturePool;
using kay::render::Tonemapper;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

using kay::tests::averageOfJitteredFrames;
using kay::tests::Image;
using kay::tests::kSize;
using kay::tests::meanDifference;
using kay::tests::UpscalerFixture;

struct TaaFixture : UpscalerFixture
{
    TaaFixture() : UpscalerFixture(AntiAliasing::Taa) {}
};

} // namespace

TEST_CASE("render::Taa: a still scene converges to the average of the jittered frames")
{
    TaaFixture fixture;
    const std::vector<f32> reference = averageOfJitteredFrames(fixture);
    // Without the jitter: the edges are jagged, each pixel all cube or all background.
    fixture.settings.antiAliasing = AntiAliasing::None;
    const Image jagged = fixture.draw();
    CHECK(fixture.renderer->historyFrames() == 0u);
    // With the TAA, after 32 frames.
    fixture.settings.antiAliasing = AntiAliasing::Taa;
    Image antialiased;
    for (u32 frame = 0; frame < 32; ++frame)
    {
        antialiased = fixture.draw();
    }
    CHECK(fixture.renderer->historyFrames() == 32u);

    // The cube is about 0.8 cd/m² bright: the jagged image differs from the reference along the silhouette.
    const f32 center = reference[(kSize / 2) * kSize + kSize / 2];
    CAPTURE(center);
    CHECK(center > 0.5f);
    const f32 jaggedError = meanDifference(jagged.luminance, reference);
    const f32 antialiasedError = meanDifference(antialiased.luminance, reference);
    CAPTURE(jaggedError);
    CAPTURE(antialiasedError);
    CHECK(jaggedError > 1e-3f);
    // The TAA comes close to the average: it blends the last frames with weights that are not all the same,
    // and it brings the history within the colors around each pixel.
    CHECK(antialiasedError < 0.3f * jaggedError);
    // Away from the silhouette nothing changes: the middle of the cube and the background.
    CHECK(antialiased.luminance[(kSize / 2) * kSize + kSize / 2] == doctest::Approx(center).epsilon(0.01));
    CHECK(antialiased.luminance[0] == doctest::Approx(0.0f));
}

TEST_CASE("render::Taa: from a smaller 3D image a still scene converges to the one at full resolution")
{
    TaaFixture fixture;
    f32 scale = 0.5f;
    SUBCASE("half of each side") {}
    SUBCASE("two thirds")
    {
        scale = 0.67f;
    }
    SUBCASE("nine tenths")
    {
        scale = 0.9f;
    }
    const std::vector<f32> reference = averageOfJitteredFrames(fixture);
    fixture.settings.antiAliasing = AntiAliasing::None;
    const f32 jaggedError = meanDifference(fixture.draw().luminance, reference);
    fixture.settings.antiAliasing = AntiAliasing::Taa;
    fixture.settings.resolutionScale = scale;
    const Image first = fixture.draw(); // stretched: nothing to blend yet
    REQUIRE(first.luminance.size() == reference.size());
    const f32 stretchedError = meanDifference(first.luminance, reference);
    Image upscaled;
    for (u32 frame = 0; frame < 96; ++frame)
    {
        upscaled = fixture.draw();
    }
    const f32 upscaledError = meanDifference(upscaled.luminance, reference);
    CAPTURE(scale);
    CAPTURE(jaggedError);
    CAPTURE(stretchedError);
    CAPTURE(upscaledError);
    CHECK(stretchedError > 1e-3f);
    CHECK(upscaledError < 0.5f * stretchedError);
    // Better than the full resolution without antialiasing.
    CHECK(upscaledError < (scale > 0.5f ? 0.7f : 1.0f) * jaggedError);
    CHECK(upscaled.luminance[0] == doctest::Approx(0.0f));
}

TEST_CASE("render::Taa: a cube that moves over a still background leaves no trail")
{
    TaaFixture fixture;
    SUBCASE("at full resolution") {}
    SUBCASE("from half of it")
    {
        fixture.settings.resolutionScale = 0.5f;
    }
    fixture.view.background = Vec3(0.2f);
    // A cube half a meter wide, square to the camera, moving right by 4 cm a frame: about 1.5 pixels.
    const f32 step = 0.04f;
    const auto placed = [](f32 x)
    {
        return glm::scale(glm::translate(Mat4(1.0f), Vec3(x, 0.0f, 0.0f)), Vec3(0.5f));
    };
    f32 x = -0.8f;
    fixture.view.instances[0] = kay::render::RenderInstance{fixture.cube, placed(x)};
    Image image;
    for (u32 frame = 0; frame < 24; ++frame)
    {
        image = fixture.draw();
        fixture.view.instances[0] = kay::render::RenderInstance{fixture.cube, placed(x + step), placed(x)};
        x += step;
    }
    image = fixture.draw();
    // The last frame drew the cube at `x`.
    const std::array<f32, 2> middle = fixture.pixelOf(Vec3(x, 0.0f, 0.25f));
    const f32 cubeLight =
        image.luminance[static_cast<usize>(middle[1]) * kSize + static_cast<usize>(middle[0])];
    const f32 background = 0.2f;
    CAPTURE(cubeLight);
    CHECK(cubeLight > background + 0.3f);

    // The pixels the cube covered in the last 10 frames and has left, more than 3 pixels behind its edge: the
    // background, as if the cube had never been there. The rows away from the top and bottom edges. The edge
    // the camera sees is the one of the front face, at z = 0.25.
    const std::array<f32, 2> edge = fixture.pixelOf(Vec3(x - 0.25f, 0.0f, 0.25f));
    const std::array<f32, 2> before = fixture.pixelOf(Vec3(x - 0.25f - 10.0f * step, 0.0f, 0.25f));
    const auto top = static_cast<usize>(fixture.pixelOf(Vec3(x, 0.15f, 0.25f))[1]);
    const auto bottom = static_cast<usize>(fixture.pixelOf(Vec3(x, -0.15f, 0.25f))[1]);
    const auto first = static_cast<usize>(std::max(before[0], 0.0f));
    const auto last = static_cast<usize>(edge[0] - 3.0f);
    REQUIRE(first + 5 < last);
    f32 worst = 0.0f;
    for (usize row = top; row <= bottom; ++row)
    {
        for (usize column = first; column <= last; ++column)
        {
            worst = std::max(worst, std::abs(image.luminance[row * kSize + column] - background));
        }
    }
    CAPTURE(first);
    CAPTURE(last);
    CAPTURE(worst);
    CHECK(worst < 0.05f * (cubeLight - background));
}

TEST_CASE("render::Taa: a light that moves over a still wall leaves no dots behind it")
{
    // The edge of a shadow, or of a light, looks for a frame like a detail thinner than a pixel where it
    // makes a step. The lock kept the history of those pixels for 16 frames: dots behind the edge, as dark as
    // the shadow or as bright as the light.
    TaaFixture fixture;
    SUBCASE("at full resolution") {}
    SUBCASE("from two thirds of it")
    {
        fixture.settings.resolutionScale = 0.67f;
    }
    SUBCASE("from half of it")
    {
        fixture.settings.resolutionScale = 0.5f;
    }
    // The front of a large cube fills the image, and a spot without a soft edge draws a disk on it.
    fixture.view.instances[0] =
        kay::render::RenderInstance{fixture.cube, glm::scale(Mat4(1.0f), Vec3(8.0f, 8.0f, 0.1f))};
    kay::render::RenderLight spot;
    spot.type = kay::assets::LightType::Spot;
    spot.position = Vec3(-0.6f, 0.0f, 3.0f);
    spot.intensity = 100.0f;
    spot.outerConeAngle = kay::math::radians(12.0f);
    spot.innerConeAngle = kay::math::radians(11.9f);
    fixture.view.lights.push_back(spot);
    Image image;
    for (u32 frame = 0; frame < 40; ++frame)
    {
        // About 1.5 pixels a frame, and a little up.
        fixture.view.lights[0].position += Vec3(0.02f, 0.005f, 0.0f);
        image = fixture.draw();
    }
    // The same place without a history: the disk as it is now.
    fixture.view.cameraCut = true;
    const Image reference = fixture.draw();
    const auto [dark, bright] = std::ranges::minmax(reference.luminance);
    CHECK(bright > 2.0f * dark);
    // Away from the edge of the disk, which the two draw differently: no pixel with a light between the two.
    const std::array<f32, 2> center =
        fixture.pixelOf(fixture.view.lights[0].position * Vec3(1.0f, 1.0f, 0.0f));
    const f32 radius = (3.0f - 0.05f) * std::tan(spot.outerConeAngle);
    const f32 edge = fixture.pixelOf(fixture.view.lights[0].position * Vec3(1.0f, 1.0f, 0.0f) +
                                     Vec3(radius, 0.0f, 0.05f))[0] -
                     center[0];
    u32 dots = 0;
    u32 checked = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const f32 distance =
                std::hypot(static_cast<f32>(x) + 0.5f - center[0], static_cast<f32>(y) + 0.5f - center[1]);
            if (std::abs(distance - edge) < 7.0f)
            {
                continue;
            }
            const usize i = usize{y} * kSize + x;
            ++checked;
            dots += std::abs(image.luminance[i] - reference.luminance[i]) > 0.25f * (bright - dark) ? 1u : 0u;
        }
    }
    CAPTURE(edge);
    CAPTURE(checked);
    CHECK(checked > kSize * kSize / 2);
    CHECK(dots == 0u);
}

TEST_CASE("render::Taa: a still cube seen from a camera that moves looks as a cube that moves the other way")
{
    // With the TAA the parts that do not move write no velocity: the TAA computes it from the depth and the
    // cameras of the two frames. The camera moving right is the same as the cube moving left in front of a
    // still camera, which writes its velocity: the frames, and what the TAA makes of them, are the same.
    constexpr u32 kFrames = 24;
    constexpr f32 kStep = 0.013f; // about 0.6 pixels a frame, on the front face of the cube
    const auto moved = [](f32 x)
    {
        return glm::translate(Mat4(1.0f), Vec3(x, 0.0f, 0.0f));
    };
    Image movingCube;
    {
        TaaFixture fixture;
        const Mat4 turned = fixture.view.instances[0].world;
        for (u32 frame = 0; frame < kFrames; ++frame)
        {
            const f32 x = -kStep * static_cast<f32>(frame);
            fixture.view.instances[0] = kay::render::RenderInstance{
                fixture.cube, moved(x) * turned,
                frame == 0 ? std::nullopt : std::optional<Mat4>(moved(x + kStep) * turned)};
            movingCube = fixture.draw();
        }
        CHECK(fixture.renderer->historyFrames() == kFrames);
    }
    Image movingCamera;
    {
        TaaFixture fixture;
        const Vec3 start = fixture.view.camera.position;
        const auto clipFromWorld = [&fixture](const Mat4& view)
        {
            return fixture.view.camera.projection * view;
        };
        Mat4 previous(1.0f);
        for (u32 frame = 0; frame < kFrames; ++frame)
        {
            fixture.view.camera.position = start + Vec3(kStep * static_cast<f32>(frame), 0.0f, 0.0f);
            fixture.view.camera.view = kay::math::lookAt(
                fixture.view.camera.position, fixture.view.camera.position - Vec3(0.0f, 0.0f, 1.0f),
                Vec3(0.0f, 1.0f, 0.0f));
            fixture.view.camera.previousClipFromWorld =
                frame == 0 ? std::nullopt : std::optional<Mat4>(previous);
            previous = clipFromWorld(fixture.view.camera.view);
            movingCamera = fixture.draw();
        }
        CHECK(fixture.renderer->historyFrames() == kFrames);
    }

    // The same image, but for the rounding of the depth. With a velocity of 0 where nothing writes it, the
    // pixels along the edges differ by up to 0.7, about as bright as the cube.
    f32 worst = 0.0f;
    for (usize i = 0; i < movingCube.luminance.size(); ++i)
    {
        worst = std::max(worst, std::abs(movingCamera.luminance[i] - movingCube.luminance[i]));
    }
    const f32 mean = meanDifference(movingCamera.luminance, movingCube.luminance);
    CAPTURE(mean);
    CAPTURE(worst);
    CHECK(mean < 1e-4f);
    CHECK(worst < 0.02f);
}

TEST_CASE("render::Taa: a still detail thinner than a pixel does not flicker")
{
    // A bar 8 mm thick, 3 m from the camera, where a pixel is 2.7 cm: each pixel along it sees it in some of
    // the points of the jitter only. Before, the history lost it in the frames where none of the neighbors
    // saw it, and the current frame counted the point of the jitter as it was, so the bar flickered with the
    // eight points of the jitter.
    TaaFixture fixture;
    const Mat4 bar = glm::scale(glm::rotate(Mat4(1.0f), kay::math::radians(10.0f), Vec3(0.0f, 0.0f, 1.0f)),
                                Vec3(1.5f, 0.008f, 0.008f));
    fixture.view.instances[0] = kay::render::RenderInstance{fixture.cube, bar};
    for (u32 frame = 0; frame < 64; ++frame)
    {
        static_cast<void>(fixture.draw());
    }
    // Eight frames more, one per point of the jitter: how much each pixel changes between them.
    std::vector<f32> lowest(usize{kSize} * kSize, 1e9f);
    std::vector<f32> highest(usize{kSize} * kSize, -1e9f);
    f32 brightest = 0.0f;
    for (u32 frame = 0; frame < kay::render::kJitterSampleCount; ++frame)
    {
        const Image image = fixture.draw();
        for (usize i = 0; i < lowest.size(); ++i)
        {
            lowest[i] = std::min(lowest[i], image.luminance[i]);
            highest[i] = std::max(highest[i], image.luminance[i]);
            brightest = std::max(brightest, image.luminance[i]);
        }
    }
    f32 worst = 0.0f;
    for (usize i = 0; i < lowest.size(); ++i)
    {
        worst = std::max(worst, highest[i] - lowest[i]);
    }
    // The bar is there, fainter than a pixel the cube covers (about 0.8), as a detail thinner than a pixel.
    CAPTURE(brightest);
    CAPTURE(worst);
    CHECK(brightest > 0.05f);
    CHECK(brightest < 0.7f);
    CHECK(worst < 0.15f * brightest);
}

TEST_CASE(
    "render::taaFilterWeights: the nine weights add up to 1 and favor the neighbors drawn nearest the center")
{
    // Without the jitter: the center first, the two sides alike.
    const kay::render::TaaFilterWeights still = kay::render::taaFilterWeights(kay::math::Vec2(0.0f));
    for (const std::array<f32, 3>& axis : {still.x, still.y})
    {
        CHECK(axis[0] + axis[1] + axis[2] == doctest::Approx(1.0f));
        CHECK(axis[0] == doctest::Approx(axis[2]));
        CHECK(axis[1] > 10.0f * axis[0]);
    }
    // The image moved half a pixel right: the center and its right neighbor were both drawn half a pixel from
    // the center of the pixel. A quarter of a pixel up: the center is nearest, then the neighbor above.
    const kay::render::TaaFilterWeights moved = kay::render::taaFilterWeights(kay::math::Vec2(0.5f, -0.25f));
    CHECK(moved.x[0] + moved.x[1] + moved.x[2] == doctest::Approx(1.0f));
    CHECK(moved.y[0] + moved.y[1] + moved.y[2] == doctest::Approx(1.0f));
    CHECK(moved.x[1] == doctest::Approx(moved.x[2]));
    CHECK(moved.x[0] < 1e-3f);
    CHECK(moved.y[1] > moved.y[0]);
    CHECK(moved.y[0] > moved.y[2]);
    // exp(-k d^2), relative to the center.
    CHECK(moved.y[0] / moved.y[1] == doctest::Approx(std::exp(-kay::render::TaaPass::kFilterSharpness *
                                                              (0.75f * 0.75f - 0.25f * 0.25f))));
}

TEST_CASE("render::Taa: turned off, the frame is the same as before it was turned on")
{
    TaaFixture fixture;
    fixture.settings.antiAliasing = AntiAliasing::None;
    const Image before = fixture.draw();
    fixture.settings.antiAliasing = AntiAliasing::Taa;
    for (u32 frame = 0; frame < 5; ++frame)
    {
        static_cast<void>(fixture.draw());
    }
    CHECK(fixture.renderer->historyFrames() == 5u);
    fixture.settings.antiAliasing = AntiAliasing::None;
    const Image after = fixture.draw();
    CHECK(fixture.renderer->historyFrames() == 0u);
    CHECK(after.bytes == before.bytes);
}

TEST_CASE("render::Taa: a new size, a cut, a view or the TAA turned off start the history over")
{
    TaaFixture fixture;
    const auto frames = [&fixture]
    {
        static_cast<void>(fixture.draw());
        return fixture.renderer->historyFrames();
    };
    CHECK(frames() == 1u);
    CHECK(frames() == 2u);
    CHECK(frames() == 3u);
    SUBCASE("a larger 3D image")
    {
        fixture.settings.resolutionScale = 2.0f;
        CHECK(frames() == 1u);
        CHECK(frames() == 2u);
        fixture.settings.resolutionScale = 1.0f;
        CHECK(frames() == 1u);
    }
    SUBCASE("but not a smaller one, which the TAA brings to the same output")
    {
        fixture.settings.resolutionScale = 0.5f;
        CHECK(frames() == 4u);
        fixture.settings.resolutionScale = 0.7f;
        CHECK(frames() == 5u);
        fixture.settings.resolutionScale = 1.0f;
        CHECK(frames() == 6u);
    }
    SUBCASE("a cut of the camera")
    {
        fixture.view.cameraCut = true;
        CHECK(frames() == 1u);
        fixture.view.cameraCut = false;
        CHECK(frames() == 2u);
    }
    SUBCASE("a view of the G-buffer, which goes without the TAA")
    {
        fixture.settings.gbufferView = GBufferView::Depth;
        CHECK(frames() == 0u);
        fixture.settings.gbufferView = GBufferView::Final;
        CHECK(frames() == 1u);
    }
    SUBCASE("the TAA turned off and on again")
    {
        fixture.settings.antiAliasing = AntiAliasing::None;
        CHECK(frames() == 0u);
        fixture.settings.antiAliasing = AntiAliasing::Taa;
        CHECK(frames() == 1u);
    }
}
