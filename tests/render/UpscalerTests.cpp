// SPDX-License-Identifier: MIT
// The upscalers that come from elsewhere, FSR 3.1 (render::Fsr3Upscaler) and SGSR 2 (render::Sgsr2Upscaler),
// on the scene of UpscalerFixture.h: what we do around them, that is what their passes read and write, the
// jitter, the velocity and the history.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "UpscalerFixture.h"
#include "doctest/doctest.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::GBufferView;
using kay::tests::averageOfJitteredFrames;
using kay::tests::Image;
using kay::tests::kSize;
using kay::tests::meanDifference;
using kay::tests::UpscalerFixture;

// Runs the test once with each.
[[nodiscard]] AntiAliasing upscalerOfSubcase()
{
    AntiAliasing upscaler = AntiAliasing::Fsr3;
    SUBCASE("FSR 3.1") {}
    SUBCASE("SGSR 2")
    {
        upscaler = AntiAliasing::Sgsr2;
    }
    CAPTURE(toString(upscaler));
    return upscaler;
}

[[nodiscard]] Image drawFrames(UpscalerFixture& fixture, u32 count)
{
    Image image = fixture.draw();
    for (u32 frame = 1; frame < count; ++frame)
    {
        image = fixture.draw();
    }
    return image;
}

} // namespace

TEST_CASE("render::Upscaler: FSR and SGSR, a still scene converges to the average of the jittered frames")
{
    const AntiAliasing upscaler = upscalerOfSubcase();
    UpscalerFixture fixture(upscaler);
    f32 scale = 1.0f;
    SUBCASE("at full resolution") {}
    SUBCASE("from 67 percent, the preset Quality")
    {
        scale = 0.67f;
    }
    SUBCASE("from 59 percent, the preset Balanced")
    {
        scale = 0.59f;
    }
    SUBCASE("from 50 percent, the preset Performance")
    {
        scale = 0.5f;
    }
    const std::vector<f32> reference = averageOfJitteredFrames(fixture);
    fixture.settings.antiAliasing = AntiAliasing::None;
    const f32 jaggedError = meanDifference(fixture.draw().luminance, reference);
    CHECK(fixture.renderer->historyFrames() == 0u);
    fixture.settings.antiAliasing = upscaler;
    fixture.settings.resolutionScale = scale;
    const Image image = drawFrames(fixture, 96);
    CHECK(fixture.renderer->historyFrames() == 96u);
    REQUIRE(image.luminance.size() == reference.size());
    const f32 error = meanDifference(image.luminance, reference);
    CAPTURE(scale);
    CAPTURE(jaggedError);
    CAPTURE(error);
    CHECK(jaggedError > 1e-3f);
    // Better than the full resolution without antialiasing, and about as good from a quarter of the pixels.
    const f32 limit = scale == 1.0f ? 0.8f : scale > 0.5f ? 0.9f : 1.1f;
    CHECK(error < limit * jaggedError);
    // Away from the silhouette nothing changes: the middle of the cube and the background.
    const f32 center = reference[(kSize / 2) * kSize + kSize / 2];
    CHECK(center > 0.5f);
    CHECK(image.luminance[(kSize / 2) * kSize + kSize / 2] == doctest::Approx(center).epsilon(0.01));
    CHECK(image.luminance[0] == doctest::Approx(0.0f));
}

TEST_CASE("render::Upscaler: FSR and SGSR, a camera that moves sees a still cube where it is")
{
    // What stands still writes no velocity: the upscalers get it from the depth and from the cameras of the
    // two frames. With one that is wrong, or that goes the other way, the edges smear over the pixels they
    // have crossed.
    const AntiAliasing upscaler = upscalerOfSubcase();
    UpscalerFixture fixture(upscaler);
    f32 limit = 1.0f;
    SUBCASE("at full resolution") {}
    SUBCASE("from half of it")
    {
        limit = 1.5f;
        fixture.settings.resolutionScale = 0.5f;
    }
    constexpr u32 kFrames = 32;
    constexpr f32 kStep = 0.013f; // about 0.6 pixels a frame, on the front face of the cube
    const Vec3 start = fixture.view.camera.position;
    Image moving;
    std::optional<Mat4> previous;
    for (u32 frame = 0; frame < kFrames; ++frame)
    {
        // To where it was at the start, in the last frame.
        const f32 x = kStep * (static_cast<f32>(frame) - static_cast<f32>(kFrames - 1));
        fixture.view.camera.position = start + Vec3(x, 0.0f, 0.0f);
        fixture.view.camera.view =
            kay::math::lookAt(fixture.view.camera.position,
                              fixture.view.camera.position - Vec3(0.0f, 0.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f));
        fixture.view.camera.previousClipFromWorld = previous;
        previous = fixture.view.camera.projection * fixture.view.camera.view;
        moving = fixture.draw();
    }
    CHECK(fixture.renderer->historyFrames() == kFrames);
    fixture.view.camera.previousClipFromWorld.reset();
    const std::vector<f32> reference = averageOfJitteredFrames(fixture);
    fixture.settings.antiAliasing = AntiAliasing::None;
    fixture.settings.resolutionScale = 1.0f;
    const f32 jaggedError = meanDifference(fixture.draw().luminance, reference);
    const f32 error = meanDifference(moving.luminance, reference);
    CAPTURE(jaggedError);
    CAPTURE(error);
    // Without the velocity, or with its sign wrong, the error is three to seven times the jagged one.
    CHECK(error < limit * jaggedError);
}

TEST_CASE("render::Upscaler: FSR and SGSR, a cube that moves over a still background leaves no trail")
{
    const AntiAliasing upscaler = upscalerOfSubcase();
    UpscalerFixture fixture(upscaler);
    SUBCASE("at full resolution") {}
    SUBCASE("from half of it")
    {
        fixture.settings.resolutionScale = 0.5f;
    }
    constexpr f32 kBackground = 0.2f;
    fixture.view.background = Vec3(kBackground);
    // As in the test of the TAA: a cube half a meter wide, moving right by 4 cm a frame, about 1.5 pixels.
    constexpr f32 kStep = 0.04f;
    const auto placed = [](f32 x)
    {
        return glm::scale(glm::translate(Mat4(1.0f), Vec3(x, 0.0f, 0.0f)), Vec3(0.5f));
    };
    f32 x = -0.8f;
    fixture.view.instances[0] = kay::render::RenderInstance{fixture.cube, placed(x)};
    Image image;
    for (u32 frame = 0; frame < 25; ++frame)
    {
        image = fixture.draw();
        if (frame < 24)
        {
            fixture.view.instances[0] =
                kay::render::RenderInstance{fixture.cube, placed(x + kStep), placed(x)};
            x += kStep;
        }
    }
    const std::array<f32, 2> middle = fixture.pixelOf(Vec3(x, 0.0f, 0.25f));
    const f32 cubeLight =
        image.luminance[static_cast<usize>(middle[1]) * kSize + static_cast<usize>(middle[0])];
    CAPTURE(cubeLight);
    CHECK(cubeLight > kBackground + 0.3f);
    // What the cube covered in the last 10 frames and has left, 3 pixels behind its edge or more.
    const std::array<f32, 2> edge = fixture.pixelOf(Vec3(x - 0.25f, 0.0f, 0.25f));
    const std::array<f32, 2> before = fixture.pixelOf(Vec3(x - 0.25f - 10.0f * kStep, 0.0f, 0.25f));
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
            worst = std::max(worst, std::abs(image.luminance[row * kSize + column] - kBackground));
        }
    }
    CAPTURE(worst);
    CHECK(worst < 0.05f * (cubeLight - kBackground));
}

TEST_CASE("render::Upscaler: FSR and SGSR, what starts its history over, and what does not")
{
    const AntiAliasing upscaler = upscalerOfSubcase();
    UpscalerFixture fixture(upscaler);
    const auto frames = [&fixture]
    {
        static_cast<void>(fixture.draw());
        return fixture.renderer->historyFrames();
    };
    CHECK(frames() == 1u);
    CHECK(frames() == 2u);
    CHECK(frames() == 3u);
    SUBCASE("a cut of the camera")
    {
        fixture.view.cameraCut = true;
        CHECK(frames() == 1u);
        fixture.view.cameraCut = false;
        CHECK(frames() == 2u);
    }
    SUBCASE("a view of the G-buffer, which goes without it")
    {
        fixture.settings.gbufferView = GBufferView::Depth;
        CHECK(frames() == 0u);
        fixture.settings.gbufferView = GBufferView::Final;
        CHECK(frames() == 1u);
    }
    SUBCASE("the TAA in its place, and back")
    {
        fixture.settings.antiAliasing = AntiAliasing::Taa;
        CHECK(frames() == 1u);
        CHECK(frames() == 2u);
        fixture.settings.antiAliasing = upscaler;
        CHECK(frames() == 1u);
    }
    SUBCASE("not the dynamic resolution, whose images are as large as they may ever be")
    {
        fixture.settings.dynamicResolution.enabled = true;
        for (const f32 scale : {0.75f, 0.5f, 0.9f, 1.0f})
        {
            fixture.settings.dynamicResolution.forcedScale = scale;
            const u32 before = fixture.renderer->historyFrames();
            CHECK(frames() == before + 1);
        }
    }
}
