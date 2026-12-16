// SPDX-License-Identifier: MIT
// The multisample antialiasing (RenderSettings::antiAliasing = AntiAliasing::Msaa), through render::Renderer.
// A cube one meter wide, white and rough, lit only by the uniform ambient light, in front of the camera: its
// silhouette and the edge between the two faces that show are the only edges of the image. The tests read
// back the image of the pass "Lighting", which the frame shows, before the exposure, and the view "MSAA
// edges".

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <vector>

#include "doctest/doctest.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::f64;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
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

constexpr u32 kSize = 128;
constexpr Format kOutputFormat = Format::Rgba8Srgb;

// One cube one meter wide, white and rough.
[[nodiscard]] kay::assets::SceneAsset cubeAsset()
{
    const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);
    kay::assets::SceneAsset asset;
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "test: cube";
    mesh.vertices = cube.vertices;
    mesh.indices.assign(cube.indices.begin(), cube.indices.end());
    kay::assets::MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size());
    part.material = 0;
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
    kay::assets::Material& material = asset.materials.emplace_back();
    material.baseColorFactor = {0.8f, 0.8f, 0.8f, 1.0f};
    material.metallicFactor = 0.0f;
    material.roughnessFactor = 1.0f;
    return asset;
}

// What a frame shows, before the exposure: the color and the luminance of each pixel, row by row from the
// top.
struct Image
{
    std::vector<std::array<f32, 3>> color;
    std::vector<f32> luminance;
};

struct MsaaFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    u32 cube = 0;

    MsaaFixture()
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = Device::create(deviceDesc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        const std::optional<u32> mesh = assets->addAsset(cubeAsset());
        REQUIRE(mesh.has_value());
        cube = *mesh;
        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kSize;
        outputDesc.height = kSize;
        outputDesc.format = kOutputFormat;
        outputDesc.usage = TextureUsage::ColorAttachment | TextureUsage::CopySource;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = kOutputFormat;
        desc.extraUsage = TextureUsage::CopySource;
        renderer = Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        renderer->declarePasses(settings);
        settings.ambientLuminance = 1.0f;
        settings.exposure.mode = ExposureMode::Manual;
        settings.exposure.ev100 = 6.0f;
        settings.tonemapper = Tonemapper::None;
        settings.dithering = false;
        settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);
        settings.antiAliasing = AntiAliasing::Msaa;

        view.camera.position = Vec3(0.0f, 0.0f, 3.0f);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.nearPlane = 0.1f;
        view.camera.ev100 = 6.0f;
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
        view.instances.push_back(kay::render::RenderInstance{cube, turned(20.0f)});
    }

    // Turned by 25 degrees around the axis of the view, so that its edges cross the rows and the columns of
    // pixels at an angle, after `tilt` degrees around X: with a tilt, its top face shows too.
    [[nodiscard]] static Mat4 turned(f32 tilt)
    {
        return glm::rotate(glm::rotate(Mat4(1.0f), kay::math::radians(25.0f), Vec3(0.0f, 0.0f, 1.0f)),
                           kay::math::radians(tilt), Vec3(1.0f, 0.0f, 0.0f));
    }

    // Draws a frame and reads back the image it shows.
    [[nodiscard]] Image draw()
    {
        TexturePool pool(*device);
        RenderGraph graph;
        const GraphTexture target =
            graph.importTexture(output, TextureState::ColorAttachment, "test: output");
        const std::optional<FrameResult> frame =
            renderer->addFrame(graph, {target, {kSize, kSize}}, view, *assets, settings);
        REQUIRE(frame.has_value());
        REQUIRE(frame->imageSize.width == kSize);
        REQUIRE(frame->imageSize.height == kSize);
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(output, TextureState::ColorAttachment);
                executed = graph.execute(pool, commands);
            }));
        REQUIRE(executed);
        const usize pixels = usize{kSize} * kSize;
        const std::optional<std::vector<std::byte>> bytes =
            device->readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == pixels * 4 * sizeof(u16));
        Image image;
        image.color.resize(pixels);
        image.luminance.resize(pixels);
        for (usize pixel = 0; pixel < pixels; ++pixel)
        {
            for (usize channel = 0; channel < 3; ++channel)
            {
                u16 half = 0;
                std::memcpy(&half, bytes->data() + (pixel * 4 + channel) * sizeof(half), sizeof(half));
                image.color[pixel][channel] = kay::math::halfToFloat(half);
            }
            const std::array<f32, 3>& color = image.color[pixel];
            image.luminance[pixel] = 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
        }
        CHECK(device->validationMessageCount() == 0u);
        CHECK(device->loaderMessageCount() == 0u);
        return image;
    }
};

// The mean of |a - b| over the pixels.
[[nodiscard]] f32 meanDifference(const std::vector<f32>& a, const std::vector<f32>& b)
{
    REQUIRE(a.size() == b.size());
    f64 sum = 0.0;
    for (usize i = 0; i < a.size(); ++i)
    {
        sum += static_cast<f64>(std::abs(a[i] - b[i]));
    }
    return static_cast<f32>(sum / static_cast<f64>(a.size()));
}

// True when a pixel of `image` within `radius` of (x, y) is the background: luminance near 0.
[[nodiscard]] bool nearBackground(const Image& image, u32 x, u32 y, u32 radius)
{
    for (u32 row = y > radius ? y - radius : 0; row <= std::min(y + radius, kSize - 1); ++row)
    {
        for (u32 column = x > radius ? x - radius : 0; column <= std::min(x + radius, kSize - 1); ++column)
        {
            if (image.luminance[usize{row} * kSize + column] < 0.01f)
            {
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_CASE("render::nearestSampleCount: the supported count nearest to the one asked for")
{
    using kay::render::nearestSampleCount;
    constexpr u32 kOneFourEight = 1u | 4u | 8u;
    CHECK(nearestSampleCount(kOneFourEight, 4) == 4u);
    CHECK(nearestSampleCount(kOneFourEight, 8) == 8u);
    CHECK(nearestSampleCount(kOneFourEight, 2) == 4u);
    CHECK(nearestSampleCount(1u | 2u | 4u, 8) == 4u);
    CHECK(nearestSampleCount(1u | 2u | 4u | 8u, 16) == 8u);
    // Between two equally near, the smaller.
    CHECK(nearestSampleCount(1u | 4u | 8u, 6) == 4u);
    CHECK(nearestSampleCount(1u | 2u | 4u, 3) == 2u);
    // Only one sample: no MSAA.
    CHECK(nearestSampleCount(1u, 4) == 1u);
}

TEST_CASE("render::gbufferBytes: the G-buffer grows with the samples")
{
    using kay::render::gbufferBytes;
    const kay::platform::Extent2D size{kSize, kSize};
    const u32 pixels = kSize * kSize;
    const u64 oneSample = gbufferBytes(size, false, 1);
    CHECK(oneSample > 0u);
    CHECK(oneSample % pixels == 0u);
    // With 4 samples, 4 times the targets, plus hdr and the depth of one sample that they resolve into.
    CHECK(gbufferBytes(size, false, 4) == 4u * oneSample + u64{pixels} * (8u + 4u));
    CHECK(gbufferBytes(size, true, 1) > oneSample);
}

TEST_CASE("render::Msaa: the edges of a still cube are smooth in one frame, the rest is the same as without")
{
    MsaaFixture fixture;
    REQUIRE((kay::render::msaaSampleCounts(*fixture.device) & 4u) != 0u);
    // The reference: the frames with the jitter and without antialiasing, averaged, eight points per pixel.
    fixture.settings.antiAliasing = AntiAliasing::None;
    fixture.settings.jitter = true;
    std::vector<f32> reference(usize{kSize} * kSize, 0.0f);
    for (u32 frame = 0; frame < kay::render::kJitterSampleCount; ++frame)
    {
        const Image image = fixture.draw();
        for (usize i = 0; i < reference.size(); ++i)
        {
            reference[i] += image.luminance[i] / static_cast<f32>(kay::render::kJitterSampleCount);
        }
    }
    fixture.settings.jitter = false;
    const Image jagged = fixture.draw();
    // MSAA 4x, in the first frame: it needs no history.
    fixture.settings.antiAliasing = AntiAliasing::Msaa;
    fixture.settings.msaa.samples = 4;
    const Image antialiased = fixture.draw();
    CHECK(fixture.renderer->msaaSamples() == 4u);

    const f32 jaggedError = meanDifference(jagged.luminance, reference);
    const f32 antialiasedError = meanDifference(antialiased.luminance, reference);
    CAPTURE(jaggedError);
    CAPTURE(antialiasedError);
    CHECK(jaggedError > 1e-3f);
    // Less than half the error: the reference has eight points per pixel, in other places than the four
    // samples, so even a perfect MSAA 4x differs from it.
    CHECK(antialiasedError < 0.5f * jaggedError);
    // Away from the silhouette nothing changes: the middle of the cube and the background.
    const usize center = (kSize / 2) * kSize + kSize / 2;
    CHECK(jagged.luminance[center] > 0.5f);
    CHECK(antialiased.luminance[center] == doctest::Approx(jagged.luminance[center]).epsilon(0.01));
    CHECK(antialiased.luminance[0] == doctest::Approx(0.0f));
    // Along the silhouette some pixels are part cube and part background.
    u32 mixed = 0;
    for (const f32 luminance : antialiased.luminance)
    {
        mixed += luminance > 0.1f * jagged.luminance[center] && luminance < 0.9f * jagged.luminance[center]
                     ? 1u
                     : 0u;
    }
    CAPTURE(mixed);
    CHECK(mixed > 20u);
    CHECK(fixture.device->memoryBudgetOverruns() == 0u);
}

TEST_CASE("render::Msaa: computing every sample gives the same image as computing the edges only")
{
    MsaaFixture fixture;
    fixture.settings.msaa.samples = 4;
    const Image edges = fixture.draw();
    fixture.settings.msaa.everySample = true;
    const Image every = fixture.draw();
    f32 worst = 0.0f;
    for (usize i = 0; i < edges.luminance.size(); ++i)
    {
        worst = std::max(worst, std::abs(edges.luminance[i] - every.luminance[i]));
    }
    CAPTURE(worst);
    // The same, but for the rounding of the half floats of hdr: the samples of a pixel inside a face differ
    // only in their position, on which the ambient light does not depend.
    CHECK(worst < 2e-3f);
}

TEST_CASE("render::Msaa: the view MSAA edges marks the edges of the surfaces, not those of the triangles")
{
    MsaaFixture fixture;
    fixture.settings.msaa.samples = 4;
    bool tilted = false;
    SUBCASE("one face square to the camera: only its silhouette, not the diagonal between its triangles") {}
    SUBCASE("two faces: the edge between them too")
    {
        tilted = true;
    }
    fixture.view.instances[0] =
        kay::render::RenderInstance{fixture.cube, MsaaFixture::turned(tilted ? 20.0f : 0.0f)};
    fixture.settings.antiAliasing = AntiAliasing::None;
    const Image jagged = fixture.draw();
    fixture.settings.antiAliasing = AntiAliasing::Msaa;
    fixture.settings.gbufferView = GBufferView::MsaaEdges;
    const Image edges = fixture.draw();

    // Red marks a pixel whose samples the pass "Lighting" computes one by one.
    u32 red = 0;
    u32 inside = 0; // red pixels away from the silhouette
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const std::array<f32, 3>& color = edges.color[usize{y} * kSize + x];
            if (color[0] > 0.99f && color[1] < 0.01f && color[2] < 0.01f)
            {
                ++red;
                inside += nearBackground(jagged, x, y, 2) ? 0u : 1u;
            }
        }
    }
    CAPTURE(red);
    CAPTURE(inside);
    // The silhouette of a face about 44 pixels wide is more than 170 pixels long.
    CHECK(red > 120u);
    if (tilted)
    {
        CHECK(inside > 20u); // the normals of the two faces differ
    }
    else
    {
        CHECK(inside == 0u);
    }
}
