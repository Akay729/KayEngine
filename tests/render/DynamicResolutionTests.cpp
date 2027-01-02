// SPDX-License-Identifier: MIT
// Tests of the dynamic resolution: render::DynamicResolution with times made up on the CPU, as a GPU would
// take for images of each size, and the frames of render::Renderer that use a part of larger textures.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/DynamicResolution.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::platform::Extent2D;
using kay::render::dynamicExtent;
using kay::render::DynamicResolution;
using kay::render::DynamicResolutionSettings;

// A GPU that takes `fixed` milliseconds whatever the size and `pixels` more for the whole output, and whose
// times arrive two frames later.
struct FakeGpu
{
    DynamicResolution resolution;
    DynamicResolutionSettings settings;
    f64 fixed = 2.0;
    f64 pixels = 10.0;
    f64 noise = 0.0; // up to this fraction more or less
    f32 largest = 1.0f;
    std::vector<f32> scales; // of each frame
    std::mt19937 random{11};

    [[nodiscard]] f64 timeAt(f32 scale) const
    {
        return fixed + pixels * static_cast<f64>(scale) * static_cast<f64>(scale);
    }
    // Draws `frames` frames and returns how many times the scale has changed.
    u32 draw(u32 frames)
    {
        u32 changes = 0;
        for (u32 i = 0; i < frames; ++i)
        {
            kay::rhi::FrameTimings timings;
            if (scales.size() >= 2)
            {
                const f64 error = (static_cast<f64>(random() % 2001) / 1000.0 - 1.0) * noise;
                timings.frameNumber = scales.size() - 1;
                timings.gpuTimesAvailable = true;
                timings.gpuMilliseconds = timeAt(scales[scales.size() - 2]) * (1.0 + error);
            }
            resolution.update(settings, largest, timings);
            changes += !scales.empty() && scales.back() != resolution.scale() ? 1u : 0u;
            scales.push_back(resolution.scale());
        }
        return changes;
    }
};

constexpr f64 kTarget = 1000.0 / 60.0;

} // namespace

TEST_CASE("render::DynamicResolution: it goes down until the GPU keeps up, and stays there")
{
    FakeGpu gpu;
    SUBCASE("a time that follows the pixels")
    {
        gpu.fixed = 0.0;
        gpu.pixels = 30.0;
    }
    SUBCASE("half of it fixed")
    {
        gpu.fixed = 11.0;
        gpu.pixels = 11.0;
    }
    SUBCASE("a GPU whose times vary by 5%")
    {
        gpu.fixed = 4.0;
        gpu.pixels = 25.0;
        gpu.noise = 0.05;
    }
    CHECK(gpu.timeAt(1.0f) > kTarget);
    gpu.draw(120);
    const f32 scale = gpu.resolution.scale();
    CAPTURE(scale);
    CHECK(gpu.timeAt(scale) <= kTarget);
    CHECK(scale >= 0.5f);
    // Not lower than it needs: two steps more would be too much.
    CHECK(gpu.timeAt(scale + 2.0f * DynamicResolution::kStep + 0.001f) > 0.9 * kTarget);
    // Ten seconds more, and not a change.
    CHECK(gpu.draw(600) == 0u);
}

TEST_CASE("render::DynamicResolution: a lighter scene gets its resolution back, one step at a time")
{
    FakeGpu gpu;
    gpu.fixed = 2.0;
    gpu.pixels = 40.0;
    gpu.draw(200);
    const f32 low = gpu.resolution.scale();
    CHECK(low < 0.7f);
    gpu.pixels = 6.0;
    gpu.scales.clear();
    const u32 changes = gpu.draw(600);
    CHECK(gpu.resolution.scale() == 1.0f);
    CHECK(changes == static_cast<u32>(std::lround((1.0f - low) / DynamicResolution::kStep)));
    CHECK(std::ranges::is_sorted(gpu.scales));
}

TEST_CASE("render::DynamicResolution: a slow frame alone changes nothing, nor do times that are missing")
{
    FakeGpu gpu;
    gpu.draw(40);
    DynamicResolution& resolution = gpu.resolution;
    kay::rhi::FrameTimings timings;
    timings.gpuTimesAvailable = true;
    for (u64 frame = 1000; frame < 1200; ++frame)
    {
        timings.frameNumber = frame;
        timings.gpuMilliseconds = frame % 20 == 0 ? 90.0 : 12.0;
        resolution.update(gpu.settings, 1.0f, timings);
    }
    CHECK(resolution.scale() == 1.0f);
    // The same frame again and again, and a GPU that cannot time its work.
    timings.gpuMilliseconds = 90.0;
    for (u32 i = 0; i < 100; ++i)
    {
        resolution.update(gpu.settings, 1.0f, timings);
    }
    timings.gpuTimesAvailable = false;
    for (u64 frame = 2000; frame < 2100; ++frame)
    {
        timings.frameNumber = frame;
        resolution.update(gpu.settings, 1.0f, timings);
    }
    CHECK(resolution.scale() == 1.0f);
}

TEST_CASE("render::DynamicResolution: it stays within the settings")
{
    FakeGpu gpu;
    gpu.pixels = 400.0; // far too much at any size
    gpu.settings.minScale = 0.7f;
    gpu.draw(200);
    CHECK(gpu.resolution.scale() == doctest::Approx(0.7f));
    gpu.settings.minScale = 0.1f; // brought back to the least there is
    gpu.draw(200);
    CHECK(gpu.resolution.scale() == doctest::Approx(DynamicResolutionSettings::kMinScale));
    // A largest scale below the current one counts at once.
    gpu.pixels = 1.0;
    gpu.draw(600);
    CHECK(gpu.resolution.scale() == 1.0f);
    gpu.largest = 0.8f;
    gpu.draw(1);
    CHECK(gpu.resolution.scale() == 0.8f);
    gpu.draw(600);
    CHECK(gpu.resolution.scale() == 0.8f);
    gpu.resolution.reset();
    CHECK(gpu.resolution.scale() == 1.0f);
    // A scale to look at counts more than the times, until it is taken away.
    gpu.largest = 1.0f;
    gpu.settings.forcedScale = 0.63f;
    gpu.draw(100);
    CHECK(gpu.resolution.scale() == 0.63f);
    gpu.settings.forcedScale = 0.0f;
    gpu.draw(600);
    CHECK(gpu.resolution.scale() == 1.0f);
}

TEST_CASE("render::dynamicExtent: even sizes, and the largest as it is")
{
    CHECK(dynamicExtent({1280, 720}, 1.0f, {1280, 720}) == Extent2D{1280, 720});
    CHECK(dynamicExtent({1281, 721}, 1.0f, {1281, 721}) == Extent2D{1281, 721});
    CHECK(dynamicExtent({1280, 720}, 0.5f, {1280, 720}) == Extent2D{640, 360});
    for (f32 scale = 0.5f; scale < 1.0f; scale += 0.05f)
    {
        CAPTURE(scale);
        const Extent2D size = dynamicExtent({1365, 767}, scale, {1365, 767});
        CHECK(size.width % 2 == 0);
        CHECK(size.height % 2 == 0);
        CHECK(std::abs(static_cast<f32>(size.width) - 1365.0f * scale) <= 1.0f);
        CHECK(std::abs(static_cast<f32>(size.height) - 767.0f * scale) <= 1.0f);
    }
    // With a largest size below that of the output.
    CHECK(dynamicExtent({1280, 720}, 0.8f, {1024, 576}) == Extent2D{1024, 576});
    CHECK(dynamicExtent({1, 1}, 0.5f, {1, 1}) == Extent2D{1, 1});
}

TEST_CASE("render::RenderSettings: the dynamic resolution works up to 100% and not for the views")
{
    kay::render::RenderSettings settings;
    CHECK(settings.hasDynamicResolution()); // on by default
    settings.resolutionScale = 2.0f;
    CHECK_FALSE(settings.hasDynamicResolution());
    settings.resolutionScale = 0.8f;
    CHECK(settings.hasDynamicResolution());
    settings.gbufferView = kay::render::GBufferView::Normal;
    CHECK_FALSE(settings.hasDynamicResolution());
    settings.gbufferView = kay::render::GBufferView::Final;
    settings.dynamicResolution.enabled = false;
    CHECK_FALSE(settings.hasDynamicResolution());
}
