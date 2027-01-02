// SPDX-License-Identifier: MIT
// The temporal antialiasing (render::TaaPass), through render::Renderer. A cube one meter wide, white and
// rough, lit only by the uniform ambient light, in front of the camera: its silhouette is the only edge of
// the image. The tests read back the image the TAA writes, which is the one the frame shows, before the
// exposure. The exposure of the screen is low (EV100 6), so the weights of the TAA, which depend on how
// bright a color is on the screen, are almost the same for every color, and its blending stays close to a
// plain average.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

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

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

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

// What a frame shows, before the exposure: the luminance of each pixel, row by row from the top, and the
// bytes as the GPU wrote them.
struct Image
{
    std::vector<f32> luminance;
    std::vector<std::byte> bytes;
    u32 width = 0;
    u32 height = 0;
};

struct TaaFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    u32 cube = 0;

    TaaFixture()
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
        settings.antiAliasing = AntiAliasing::Taa;

        view.camera.position = Vec3(0.0f, 0.0f, 3.0f);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.nearPlane = 0.1f;
        view.camera.ev100 = 6.0f;
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
        // Turned, so that its edges cross the rows and the columns of pixels at an angle.
        const Mat4 turned =
            glm::rotate(glm::rotate(Mat4(1.0f), kay::math::radians(25.0f), Vec3(0.0f, 0.0f, 1.0f)),
                        kay::math::radians(20.0f), Vec3(1.0f, 0.0f, 0.0f));
        view.instances.push_back(kay::render::RenderInstance{cube, turned});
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
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.transition(output, TextureState::ColorAttachment);
                executed = graph.execute(pool, commands);
            }));
        REQUIRE(executed);
        Image image;
        image.width = frame->shownSize.width;
        image.height = frame->shownSize.height;
        const usize pixels = usize{image.width} * image.height;
        std::optional<std::vector<std::byte>> bytes = device->readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == pixels * 4 * sizeof(u16));
        image.luminance.resize(pixels);
        for (usize pixel = 0; pixel < pixels; ++pixel)
        {
            std::array<f32, 3> color{};
            for (usize channel = 0; channel < 3; ++channel)
            {
                u16 half = 0;
                std::memcpy(&half, bytes->data() + (pixel * 4 + channel) * sizeof(half), sizeof(half));
                color[channel] = kay::math::halfToFloat(half);
            }
            image.luminance[pixel] = 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
        }
        image.bytes = std::move(*bytes);
        CHECK(device->validationMessageCount() == 0u);
        return image;
    }

    // The pixel where the camera sees `point`.
    [[nodiscard]] std::array<f32, 2> pixelOf(const Vec3& point) const
    {
        const Vec4 clip = view.camera.projection * view.camera.view * Vec4(point, 1.0f);
        return {(0.5f + 0.5f * clip.x / clip.w) * static_cast<f32>(kSize),
                (0.5f - 0.5f * clip.y / clip.w) * static_cast<f32>(kSize)};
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

} // namespace

TEST_CASE("render::Taa: a still scene converges to the average of the jittered frames")
{
    TaaFixture fixture;
    // The reference: the frames with the jitter and without the TAA, averaged. The jitter has
    // kJitterSampleCount positions, so more frames would only repeat them.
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
    // Without the jitter: the edges are jagged, each pixel all cube or all background.
    fixture.settings.jitter = false;
    const Image jagged = fixture.draw();
    CHECK(fixture.renderer->taaHistoryFrames() == 0u);
    // With the TAA, after 32 frames.
    fixture.settings.antiAliasing = AntiAliasing::Taa;
    Image antialiased;
    for (u32 frame = 0; frame < 32; ++frame)
    {
        antialiased = fixture.draw();
    }
    CHECK(fixture.renderer->taaHistoryFrames() == 32u);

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
    // The reference: at full resolution, the average of the jittered frames.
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
        CHECK(fixture.renderer->taaHistoryFrames() == kFrames);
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
        CHECK(fixture.renderer->taaHistoryFrames() == kFrames);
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
    CHECK(fixture.renderer->taaHistoryFrames() == 5u);
    fixture.settings.antiAliasing = AntiAliasing::None;
    const Image after = fixture.draw();
    CHECK(fixture.renderer->taaHistoryFrames() == 0u);
    CHECK(after.bytes == before.bytes);
}

TEST_CASE("render::Taa: a new size, a cut, a view or the TAA turned off start the history over")
{
    TaaFixture fixture;
    const auto frames = [&fixture]
    {
        static_cast<void>(fixture.draw());
        return fixture.renderer->taaHistoryFrames();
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
