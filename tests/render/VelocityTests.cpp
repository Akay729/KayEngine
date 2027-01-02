// SPDX-License-Identifier: MIT
// The jitter of the projection (jitterOffset and jitterProjection in render/FrameConstantsBuffer.h) and the
// velocity the pass "GBuffer" writes, through render::Renderer. The scene of the shadow tests without the
// light: a floor, its top at y = 0, and a cube one meter wide between y = 1 and y = 2, seen from above and
// from the side. The tests read the velocity target back and compare it with the velocity the CPU computes
// for the center of each pixel: where the camera sees a plane there, and where that point was in the frame
// before.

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
#include "kay/platform/Window.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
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
using kay::u16;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::math::Vec4;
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
// The velocity of something that stands still, in uv units: what a frame without movement may leave.
constexpr f32 kStill = 1e-5f;

[[nodiscard]] f32 srgbToLinear(f32 value)
{
    return std::pow((value + 0.055f) / 1.055f, 2.4f);
}

// The uv of a clip-space position: x right and y down, from 0 to 1 across the image.
[[nodiscard]] Vec2 uvOf(const Vec4& clip)
{
    return {0.5f + 0.5f * clip.x / clip.w, 0.5f - 0.5f * clip.y / clip.w};
}

// One cube one meter wide, for both the floor and the floating cube.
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

// What a frame left: the velocity, one (x, y) a pixel row by row from the top, empty when the frame did not
// compute it; the image, one linear RGB color a pixel; the jitter.
struct DrawnFrame
{
    std::vector<Vec2> velocity;
    std::vector<std::array<f32, 3>> image;
    Vec2 jitter{0.0f};
};

struct VelocityFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    u32 cube = 0;

    VelocityFixture()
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
        settings.ambientLuminance = 0.0f;
        settings.exposure.mode = ExposureMode::Manual;
        settings.tonemapper = Tonemapper::None;
        settings.dithering = false;
        // The jitter only where a test asks for it, without the TAA.
        settings.antiAliasing = kay::render::AntiAliasing::None;
        settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);

        view.camera.position = Vec3(0.0f, 5.0f, 5.0f);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.nearPlane = 0.1f;
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
        // The floor: 8 x 8 m, 0.2 thick, its top at y = 0. The cube: from y = 1 to y = 2.
        const Mat4 floor =
            glm::scale(glm::translate(Mat4(1.0f), Vec3(0.0f, -0.1f, 0.0f)), Vec3(8.0f, 0.2f, 8.0f));
        view.instances.push_back(kay::render::RenderInstance{cube, floor});
        view.instances.push_back(
            kay::render::RenderInstance{cube, glm::translate(Mat4(1.0f), Vec3(0.0f, 1.5f, 0.0f))});
    }

    // Draws a frame and reads back its velocity, if it computed it, and the image it shows.
    [[nodiscard]] DrawnFrame draw()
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

        DrawnFrame drawn;
        drawn.jitter = frame->jitter;
        const usize pixels = usize{kSize} * kSize;
        const auto readHalfs = [&](GraphTexture texture, usize channels, usize used, auto&& store)
        {
            const std::optional<std::vector<std::byte>> bytes =
                device->readTexture(graph.texture(texture), 0);
            REQUIRE(bytes.has_value());
            REQUIRE(bytes->size() == pixels * channels * sizeof(u16));
            for (usize pixel = 0; pixel < pixels; ++pixel)
            {
                for (usize channel = 0; channel < used; ++channel)
                {
                    u16 half = 0;
                    std::memcpy(&half, bytes->data() + (pixel * channels + channel) * sizeof(half),
                                sizeof(half));
                    store(pixel, channel, kay::math::halfToFloat(half));
                }
            }
        };
        if (frame->velocity.isValid())
        {
            drawn.velocity.resize(pixels);
            readHalfs(frame->velocity, 2, 2, [&](usize pixel, usize channel, f32 value)
                      { drawn.velocity[pixel][static_cast<Vec2::length_type>(channel)] = value; });
        }
        drawn.image.resize(pixels);
        readHalfs(frame->image, 4, 3,
                  [&](usize pixel, usize channel, f32 value) { drawn.image[pixel][channel] = value; });
        CHECK(device->validationMessageCount() == 0u);
        return drawn;
    }

    // Where the ray through the center of pixel (column, row) meets the plane y = `height`.
    [[nodiscard]] Vec3 pointOnPlane(u32 column, u32 row, f32 height) const
    {
        const Mat4 worldFromClip = glm::inverse(view.camera.projection * view.camera.view);
        const f32 x = 2.0f * (static_cast<f32>(column) + 0.5f) / static_cast<f32>(kSize) - 1.0f;
        const f32 y = 1.0f - 2.0f * (static_cast<f32>(row) + 0.5f) / static_cast<f32>(kSize);
        // Reversed Z: the near plane at depth 1, twice as far at 0.5.
        const Vec4 nearPoint = worldFromClip * Vec4(x, y, 1.0f, 1.0f);
        const Vec4 farPoint = worldFromClip * Vec4(x, y, 0.5f, 1.0f);
        const Vec3 start = Vec3(nearPoint) / nearPoint.w;
        const Vec3 direction = Vec3(farPoint) / farPoint.w - start;
        return start + direction * ((height - start.y) / direction.y);
    }

    // The velocity of pixel (column, row) when the surface there is `point` now and was at `point + moved` in
    // the frame before, seen through `previousClipFromWorld`.
    [[nodiscard]] static Vec2 expectedVelocity(u32 column, u32 row, const Vec3& point, const Vec3& moved,
                                               const Mat4& previousClipFromWorld)
    {
        const Vec2 now((static_cast<f32>(column) + 0.5f) / static_cast<f32>(kSize),
                       (static_cast<f32>(row) + 0.5f) / static_cast<f32>(kSize));
        return now - uvOf(previousClipFromWorld * Vec4(point + moved, 1.0f));
    }
};

// Checks the velocity of every pixel where the camera sees the plane y = `height` within `inside` (a test on
// the point), against expectedVelocity; returns how many pixels it checked.
template <typename Inside>
u32 checkVelocityOnPlane(const VelocityFixture& fixture, const DrawnFrame& frame, f32 height, Inside&& inside,
                         const Vec3& moved, const Mat4& previousClipFromWorld)
{
    u32 checked = 0;
    u32 wrong = 0;
    f32 worst = 0.0f;
    for (u32 row = 0; row < kSize; ++row)
    {
        for (u32 column = 0; column < kSize; ++column)
        {
            const Vec3 point = fixture.pointOnPlane(column, row, height);
            if (!inside(point))
            {
                continue;
            }
            const Vec2 expected =
                VelocityFixture::expectedVelocity(column, row, point, moved, previousClipFromWorld);
            const Vec2 found = frame.velocity[usize{row} * kSize + column];
            const f32 error = glm::length(found - expected);
            const f32 tolerance = 0.02f * glm::length(expected) + 1e-4f;
            worst = std::max(worst, error / tolerance);
            wrong += error > tolerance ? 1u : 0u;
            ++checked;
        }
    }
    CAPTURE(checked);
    CAPTURE(worst);
    CHECK(wrong == 0u);
    return checked;
}

} // namespace

TEST_CASE("render::jitterSampleCount: as many positions for each pixel of the output")
{
    using kay::render::jitterSampleCount;
    CHECK(jitterSampleCount({1280, 720}, {1280, 720}) == 8u);
    CHECK(jitterSampleCount({640, 360}, {1280, 720}) == 32u);
    CHECK(jitterSampleCount({900, 506}, {1280, 720}) == 24u); // 2.02 pixels
    CHECK(jitterSampleCount({2560, 1440}, {1280, 720}) == 8u);
    CHECK(jitterSampleCount({0, 0}, {1280, 720}) == 128u);
}

TEST_CASE("render::jitterOffset: eight positions inside the pixel, around its center, then again")
{
    using kay::render::jitterOffset;
    using kay::render::kJitterSampleCount;
    REQUIRE(kJitterSampleCount == 8u);
    // The first is point 1 of the Halton sequences, (1/2, 1/3), centered.
    CHECK(jitterOffset(0).x == doctest::Approx(0.0f));
    CHECK(jitterOffset(0).y == doctest::Approx(-1.0f / 6.0f));
    Vec2 sum(0.0f);
    for (u32 frame = 0; frame < kJitterSampleCount; ++frame)
    {
        CAPTURE(frame);
        const Vec2 offset = jitterOffset(frame);
        CHECK(offset.x >= -0.5f);
        CHECK(offset.x < 0.5f);
        CHECK(offset.y >= -0.5f);
        CHECK(offset.y < 0.5f);
        // All different, and the same again kJitterSampleCount frames later.
        for (u32 other = 0; other < frame; ++other)
        {
            CHECK(jitterOffset(other) != offset);
        }
        CHECK(jitterOffset(frame + kJitterSampleCount) == offset);
        CHECK(jitterOffset(frame + 100 * kJitterSampleCount) == offset);
        CHECK(jitterOffset(frame, 32) == offset); // more positions begin with the same
        CHECK(jitterOffset(frame + 32, 32) == offset);
        sum += offset;
    }
    // Spread around the center of the pixel.
    CHECK(std::abs(sum.x / static_cast<f32>(kJitterSampleCount)) < 0.1f);
    CHECK(std::abs(sum.y / static_cast<f32>(kJitterSampleCount)) < 0.1f);
}

TEST_CASE("render::jitterProjection: every point moves by the offset in pixels, at any depth")
{
    const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.5f, 0.1f);
    const kay::platform::Extent2D size{300, 200};
    const Vec2 offset(0.25f, -0.4f);
    const Mat4 jittered = kay::render::jitterProjection(projection, offset, size);
    const auto pixelOf = [&size](const Vec4& clip)
    {
        const Vec2 uv = uvOf(clip);
        return Vec2(uv.x * static_cast<f32>(size.width), uv.y * static_cast<f32>(size.height));
    };
    for (const Vec3 point : {Vec3(0.0f, 0.0f, -0.5f), Vec3(1.0f, -0.5f, -3.0f), Vec3(-20.0f, 7.0f, -100.0f)})
    {
        CAPTURE(point.z);
        const Vec4 before = projection * Vec4(point, 1.0f);
        const Vec4 after = jittered * Vec4(point, 1.0f);
        const Vec2 moved = pixelOf(after) - pixelOf(before);
        CHECK(moved.x == doctest::Approx(offset.x).epsilon(1e-3));
        CHECK(moved.y == doctest::Approx(offset.y).epsilon(1e-3));
        // The depth does not change.
        CHECK(after.z / after.w == doctest::Approx(before.z / before.w).epsilon(1e-6));
    }
    // No offset, no change.
    CHECK(kay::render::jitterProjection(projection, Vec2(0.0f), size) == projection);
}

TEST_CASE("render::Velocity: still, with the jitter, nothing moves; without it nothing is computed")
{
    VelocityFixture fixture;
    SUBCASE("the jitter moves the projection every frame, and the velocity stays 0")
    {
        fixture.settings.jitter = true;
        Vec2 previousJitter(0.0f);
        for (u32 frame = 0; frame < 3; ++frame)
        {
            CAPTURE(frame);
            const DrawnFrame drawn = fixture.draw();
            // The renderer counts its frames from 0.
            CHECK(drawn.jitter == kay::render::jitterOffset(frame));
            CHECK(drawn.jitter != previousJitter);
            previousJitter = drawn.jitter;
            REQUIRE(drawn.velocity.size() == usize{kSize} * kSize);
            f32 largest = 0.0f;
            for (const Vec2& velocity : drawn.velocity)
            {
                largest = std::max({largest, std::abs(velocity.x), std::abs(velocity.y)});
            }
            CAPTURE(largest);
            CHECK(largest < kStill);
        }
    }
    SUBCASE("without the jitter")
    {
        const DrawnFrame drawn = fixture.draw();
        CHECK(drawn.velocity.empty());
        CHECK(drawn.jitter == Vec2(0.0f));
    }
    SUBCASE("with the jitter, but another view of the G-buffer shown")
    {
        fixture.settings.jitter = true;
        fixture.settings.gbufferView = GBufferView::Depth;
        const DrawnFrame drawn = fixture.draw();
        CHECK(drawn.velocity.empty());
        CHECK(drawn.jitter == Vec2(0.0f));
    }
}

TEST_CASE("render::Velocity: a camera that moved moves every pixel of the floor by as much as it should")
{
    VelocityFixture fixture;
    // The view Velocity computes it without the jitter, so each pixel shows the surface at its center.
    fixture.settings.gbufferView = GBufferView::Velocity;
    // In the frame before the camera stood 0.1 m to the right, and 0.05 m lower.
    const Vec3 step(0.1f, -0.05f, 0.0f);
    const Mat4 previous =
        fixture.view.camera.projection *
        kay::math::lookAt(fixture.view.camera.position + step, step, Vec3(0.0f, 1.0f, 0.0f));
    fixture.view.camera.previousClipFromWorld = previous;
    const DrawnFrame drawn = fixture.draw();
    REQUIRE(drawn.velocity.size() == usize{kSize} * kSize);
    CHECK(drawn.jitter == Vec2(0.0f));
    // The floor in front of the cube, away from its edges: nothing hides it there.
    const auto floorInFront = [](const Vec3& point)
    {
        return std::abs(point.x) < 3.5f && point.z > 0.6f && point.z < 3.5f;
    };
    CHECK(checkVelocityOnPlane(fixture, drawn, 0.0f, floorInFront, Vec3(0.0f), previous) > 1000u);
}

TEST_CASE("render::Velocity: a cube that moved has the velocity of its movement, the floor none")
{
    VelocityFixture fixture;
    fixture.settings.gbufferView = GBufferView::Velocity;
    // In the frame before the cube was 0.2 m to the left: each point of it was at point - (0.2, 0, 0).
    const Vec3 moved(-0.2f, 0.0f, 0.0f);
    fixture.view.instances[1].previousWorld = glm::translate(Mat4(1.0f), Vec3(0.0f, 1.5f, 0.0f) + moved);
    const DrawnFrame drawn = fixture.draw();
    REQUIRE(drawn.velocity.size() == usize{kSize} * kSize);
    const Mat4 clipFromWorld = fixture.view.camera.projection * fixture.view.camera.view;

    // The top of the cube, away from its edges.
    const auto topOfCube = [](const Vec3& point)
    {
        return std::abs(point.x) < 0.4f && std::abs(point.z) < 0.4f;
    };
    CHECK(checkVelocityOnPlane(fixture, drawn, 2.0f, topOfCube, moved, clipFromWorld) > 50u);
    // Its center moved right on the screen, by several pixels.
    const kay::math::Vec2 center = uvOf(clipFromWorld * Vec4(0.0f, 2.0f, 0.0f, 1.0f));
    const Vec2 velocity =
        drawn.velocity[static_cast<usize>(center.y * kSize) * kSize + static_cast<usize>(center.x * kSize)];
    CHECK(velocity.x * static_cast<f32>(kSize) > 2.0f);

    // The floor in front of the cube stands still.
    const auto floorInFront = [](const Vec3& point)
    {
        return std::abs(point.x) < 3.5f && point.z > 0.6f && point.z < 3.5f;
    };
    CHECK(checkVelocityOnPlane(fixture, drawn, 0.0f, floorInFront, Vec3(0.0f), clipFromWorld) > 1000u);
    // Where nothing is drawn the velocity is 0: the corner of the image looks beyond the floor.
    CHECK(drawn.velocity[0] == Vec2(0.0f));
}

TEST_CASE("render::Velocity: the view shows still surfaces middle gray and moving ones redder or greener")
{
    VelocityFixture fixture;
    fixture.settings.gbufferView = GBufferView::Velocity;
    // The jitter would shake the view: it stays off while a view is shown.
    fixture.settings.jitter = true;
    fixture.view.instances[1].previousWorld = glm::translate(Mat4(1.0f), Vec3(-0.2f, 1.5f, 0.0f));
    const DrawnFrame drawn = fixture.draw();
    CHECK(drawn.jitter == Vec2(0.0f));
    const Mat4 clipFromWorld = fixture.view.camera.projection * fixture.view.camera.view;
    const auto pixel = [&](const Vec3& point)
    {
        const Vec2 uv = uvOf(clipFromWorld * Vec4(point, 1.0f));
        return drawn.image[static_cast<usize>(uv.y * kSize) * kSize + static_cast<usize>(uv.x * kSize)];
    };

    // The floor stands still: middle gray, as the screen shows it.
    const std::array<f32, 3> floor = pixel(Vec3(1.5f, 0.0f, 2.0f));
    for (const f32 channel : floor)
    {
        CHECK(channel == doctest::Approx(srgbToLinear(0.5f)).epsilon(0.01));
    }
    // The cube moved right: redder, about as green and blue.
    const std::array<f32, 3> cube = pixel(Vec3(0.0f, 2.0f, 0.0f));
    CHECK(cube[0] > floor[0] + 0.1f);
    CHECK(cube[2] == doctest::Approx(floor[2]).epsilon(0.01));
    // Where nothing is drawn, black.
    CHECK(drawn.image[0] == std::array<f32, 3>{0.0f, 0.0f, 0.0f});
}
