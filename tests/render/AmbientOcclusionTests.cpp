// SPDX-License-Identifier: MIT
// The ambient occlusion (render::AmbientOcclusionPass) on the GPU. The pass "GBuffer" draws scenes made of
// boxes, whose occlusion is known: an open floor gets all of the ambient light; a point of a floor at the
// foot of a wall gets half of it, because the wall hides half of the hemisphere weighted with the cosine,
// from any camera. The filter alone runs on images that the tests upload. The shader is
// shaders/ambient_occlusion.slang; what the pass "Lighting" does with the result is in LightingTests.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <glm/packing.hpp>

#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::AmbientOcclusionPass;
using kay::render::AmbientOcclusionQuality;
using kay::render::AmbientOcclusionSettings;
using kay::render::FrameConstantsBuffer;
using kay::render::GBufferPass;
using kay::render::GBufferTargets;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::RenderView;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

constexpr u32 kSize = 256; // of the images of the scenes
constexpr f32 kNearPlane = 0.1f;
constexpr f32 kRadius = 0.5f; // meters, the default of the settings

[[nodiscard]] std::vector<std::byte> readShader(const char* name)
{
    std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / name);
    REQUIRE(shader.has_value());
    return std::move(*shader);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// An image of the ambient occlusion: one byte per pixel, row by row from the top.
struct OcclusionImage
{
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> values;

    [[nodiscard]] f32 at(u32 x, u32 y) const
    {
        REQUIRE(x < width);
        REQUIRE(y < height);
        return static_cast<f32>(values[usize{y} * width + x]) / 255.0f;
    }
};

[[nodiscard]] OcclusionImage readOcclusion(Device& device, TextureHandle texture, u32 width, u32 height)
{
    const std::optional<std::vector<std::byte>> bytes = device.readTexture(texture, 0);
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() == usize{width} * height);
    OcclusionImage image{width, height, std::vector<u8>(bytes->size())};
    std::memcpy(image.values.data(), bytes->data(), bytes->size());
    return image;
}

// The device, a box one meter wide on it, what the frame needs and the passes, destroyed in the reverse
// order.
struct SceneFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<kay::render::FrameGeometry> geometry;
    std::optional<GBufferPass> gbufferPass;
    std::optional<AmbientOcclusionPass> pass;
    u32 box = 0;

    SceneFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = Device::create(desc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);
        kay::assets::SceneAsset asset;
        kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
        mesh.name = "test: box";
        mesh.vertices = cube.vertices;
        mesh.indices.assign(cube.indices.begin(), cube.indices.end());
        kay::assets::MeshPart part;
        part.indexCount = static_cast<u32>(mesh.indices.size());
        part.material = 0;
        mesh.parts.push_back(part);
        asset.materials.emplace_back();
        const std::optional<u32> first = assets->addAsset(asset);
        REQUIRE(first.has_value());
        box = *first;
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        geometry.emplace(*device);
        const std::vector<std::byte> gbufferShader = readShader("gbuffer.spv");
        kay::render::GBufferPassDesc gbufferDesc;
        gbufferDesc.shader = gbufferShader;
        gbufferPass = GBufferPass::create(*device, gbufferDesc);
        REQUIRE(gbufferPass.has_value());
        const std::vector<std::byte> shader = readShader("ambient_occlusion.spv");
        kay::render::AmbientOcclusionPassDesc passDesc;
        passDesc.shader = shader;
        pass = AmbientOcclusionPass::create(*device, passDesc);
        REQUIRE(pass.has_value());
    }

    // A view of `position` toward `target`, 60 degrees wide, without instances.
    [[nodiscard]] static RenderView lookAt(const Vec3& position, const Vec3& target, const Vec3& up)
    {
        RenderView view;
        view.camera.position = position;
        view.camera.view = kay::math::lookAt(position, target, up);
        view.camera.nearPlane = kNearPlane;
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, kNearPlane);
        return view;
    }

    // Adds to `view` a box that spans from `low` to `high`, in meters.
    void addBox(RenderView& view, const Vec3& low, const Vec3& high) const
    {
        Mat4 transform = glm::translate(Mat4(1.0f), (low + high) * 0.5f);
        transform = glm::scale(transform, high - low);
        view.instances.push_back(kay::render::RenderInstance{box, transform});
    }

    // Draws `view` into the G-buffer, `size` pixels on each side, and computes its ambient occlusion.
    [[nodiscard]] OcclusionImage occlusionOf(const RenderView& view, const AmbientOcclusionSettings& settings,
                                             u32 size = kSize)
    {
        TexturePool pool(*device);
        RenderGraph graph;
        const GBufferTargets targets = kay::render::createGBufferTargets(graph, {size, size});
        const u64 constants = frameConstants->write(view.camera, targets.size, 0);
        REQUIRE(geometry->update(view, *assets));
        gbufferPass->addPass(graph, targets, constants, *geometry, *assets, {});
        const GraphTexture occlusion =
            pass->addPasses(graph, targets, constants, settings, TextureUsage::CopySource);
        bool executed = false;
        REQUIRE(device->submitImmediate([&](CommandList& commands)
                                        { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
        return readOcclusion(*device, graph.texture(occlusion), size, size);
    }
};

// The highest quality: what the others approximate.
[[nodiscard]] AmbientOcclusionSettings ultra()
{
    AmbientOcclusionSettings settings;
    settings.radius = kRadius;
    settings.quality = AmbientOcclusionQuality::Ultra;
    return settings;
}

// The occlusion at the pixel of `image` that shows the world-space `point` through the camera of `view`.
[[nodiscard]] f32 occlusionAt(const OcclusionImage& image, const RenderView& view, const Vec3& point)
{
    const kay::math::Vec4 clip =
        view.camera.projection * view.camera.view * kay::math::Vec4(point.x, point.y, point.z, 1.0f);
    const f32 x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<f32>(image.width);
    const f32 y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<f32>(image.height);
    REQUIRE(x >= 0.0f);
    REQUIRE(y >= 0.0f);
    return image.at(static_cast<u32>(x), static_cast<u32>(y));
}

[[nodiscard]] f32 smallestOf(const OcclusionImage& image)
{
    return static_cast<f32>(*std::min_element(image.values.begin(), image.values.end())) / 255.0f;
}

// A floor, whose top is at y = 0, and a wall 3 m high that rises from it, whose face is at z = 0.
void addFloorAndWall(const SceneFixture& fixture, RenderView& view)
{
    fixture.addBox(view, Vec3(-10.0f, -0.1f, -1.0f), Vec3(10.0f, 0.0f, 10.0f));
    fixture.addBox(view, Vec3(-10.0f, 0.0f, -0.1f), Vec3(10.0f, 3.0f, 0.0f));
}

// Mirror of the push constants of shaders/ambient_occlusion.slang: 40 bytes.
struct FilterConstants
{
    u64 frame = 0;
    u32 depth = 0;
    u32 normal = 0;
    u32 source = 0;
    u32 scale = 1;
    u32 sliceCount = 0;
    u32 stepCount = 0;
    f32 radius = 0.0f;
    f32 intensity = 1.0f;
};
static_assert(sizeof(FilterConstants) == 40 && offsetof(FilterConstants, source) == 16 &&
              offsetof(FilterConstants, intensity) == 36);

// The filter alone, on a source and a depth that the test makes.
struct FilterFixture
{
    std::optional<Device> device;
    std::optional<FrameConstantsBuffer> frameConstants;
    PipelineHandle pipeline;

    FilterFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = Device::create(desc);
        REQUIRE(device.has_value());
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        const std::vector<std::byte> shader = readShader("ambient_occlusion.spv");
        kay::rhi::GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = shader;
        pipelineDesc.fragmentEntryPoint = "psFilter";
        pipelineDesc.colorFormats = {kay::render::kAmbientOcclusionFormat};
        pipelineDesc.cullMode = kay::rhi::CullMode::None;
        pipelineDesc.debugName = "test: filter";
        pipeline = device->createGraphicsPipeline(pipelineDesc);
        REQUIRE(pipeline.isValid());
    }
    ~FilterFixture()
    {
        if (device)
        {
            device->destroyPipeline(pipeline);
        }
    }
    FilterFixture(const FilterFixture&) = delete;
    FilterFixture& operator=(const FilterFixture&) = delete;

    // A width x height texture with what `pixel` gives for each of its pixels.
    template <typename Value>
    [[nodiscard]] TextureHandle upload(u32 width, u32 height, Format format,
                                       const std::function<Value(u32, u32)>& pixel)
    {
        std::vector<Value> values;
        for (u32 y = 0; y < height; ++y)
        {
            for (u32 x = 0; x < width; ++x)
            {
                values.push_back(pixel(x, y));
            }
        }
        kay::rhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = format;
        desc.usage = TextureUsage::Sampled;
        desc.debugName = "test: filter input";
        const TextureHandle texture = device->createTexture(desc);
        REQUIRE(texture.isValid());
        REQUIRE(device->uploadTexture(texture, 0, std::as_bytes(std::span<const Value>(values))));
        return texture;
    }

    // The filtered image, width x height pixels, of a source as large, or half as large with scale 2.
    // `source` gives the visibility of the source, in 255ths, and `depth` the reversed-Z depth of the image,
    // which the source also has at its pixels.
    [[nodiscard]] OcclusionImage filter(u32 width, u32 height, u32 scale,
                                        const std::function<u8(u32, u32)>& source,
                                        const std::function<f32(u32, u32)>& depth, f32 intensity = 1.0f)
    {
        const std::function<u32(u32, u32)> pair = [&](u32 x, u32 y)
        {
            return glm::packHalf2x16(
                glm::vec2(static_cast<f32>(source(x, y)) / 255.0f, depth(x * scale, y * scale)));
        };
        const TextureHandle sourceTexture =
            upload<u32>((width + scale - 1) / scale, (height + scale - 1) / scale, Format::Rg16Float, pair);
        const TextureHandle depthTexture = upload<f32>(width, height, Format::D32Float, depth);
        device->flushUploads();
        TexturePool pool(*device);
        RenderGraph graph;
        const GraphTexture sourceImage =
            graph.importTexture(sourceTexture, TextureState::ShaderRead, "test: source");
        const GraphTexture depthImage =
            graph.importTexture(depthTexture, TextureState::ShaderRead, "test: depth");
        const GraphTexture filtered =
            graph.createTexture({width, height, kay::render::kAmbientOcclusionFormat,
                                 TextureUsage::CopySource, "test: filtered"});
        FilterConstants constants;
        constants.frame = frameConstants->write({}, {width, height}, 0);
        constants.depth = device->textureIndex(depthTexture);
        constants.source = device->textureIndex(sourceTexture);
        constants.scale = scale;
        constants.intensity = intensity;
        graph.addPass("test: filter")
            .read(sourceImage)
            .read(depthImage)
            .colorAttachment(filtered, kay::rhi::LoadOp::DontCare)
            .execute(
                [this, constants](CommandList& commands)
                {
                    commands.bindPipeline(pipeline);
                    commands.pushConstants(constants);
                    commands.draw(3);
                });
        bool executed = false;
        REQUIRE(device->submitImmediate([&](CommandList& commands)
                                        { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
        OcclusionImage image = readOcclusion(*device, graph.texture(filtered), width, height);
        device->destroyTexture(sourceTexture);
        device->destroyTexture(depthTexture);
        return image;
    }
};

// Pixels of `image` that differ from `expected(x, y)` by more than `tolerance` bytes, at least `margin`
// pixels from the edges.
[[nodiscard]] u32 countWrong(const OcclusionImage& image, const std::function<int(u32, u32)>& expected,
                             int tolerance, u32 margin = 0)
{
    u32 wrong = 0;
    for (u32 y = margin; y + margin < image.height; ++y)
    {
        for (u32 x = margin; x + margin < image.width; ++x)
        {
            const int value = image.values[usize{y} * image.width + x];
            wrong += std::abs(value - expected(x, y)) > tolerance ? 1u : 0u;
        }
    }
    return wrong;
}

// Nine values, one for each pixel of a 3 x 3 cell, as the pattern of the first pass makes them: their average
// is 128.
[[nodiscard]] u8 patternAt(u32 x, u32 y)
{
    constexpr std::array<u8, 9> kValues = {28, 178, 78, 203, 103, 153, 53, 228, 128};
    return kValues[(y % 3) * 3 + x % 3];
}

} // namespace

TEST_CASE("render::AmbientOcclusionPass: nothing hides the light of an open floor")
{
    SceneFixture fixture;
    AmbientOcclusionSettings settings = ultra();
    Vec3 position(0.0f);
    Vec3 target(0.0f);
    Vec3 up(0.0f, 0.0f, -1.0f);
    SUBCASE("from above")
    {
        position = Vec3(0.0f, 3.0f, 0.0f);
    }
    SUBCASE("aslant")
    {
        position = Vec3(0.5f, 1.5f, 3.0f);
        up = Vec3(0.0f, 1.0f, 0.0f);
    }
    SUBCASE("at a grazing angle, to the horizon")
    {
        position = Vec3(0.0f, 0.3f, 4.0f);
        target = Vec3(0.3f, 0.0f, 0.0f);
        up = Vec3(0.0f, 1.0f, 0.0f);
    }
    SUBCASE("aslant, with a few directions and at half resolution")
    {
        position = Vec3(0.5f, 1.5f, 3.0f);
        up = Vec3(0.0f, 1.0f, 0.0f);
        settings.quality = AmbientOcclusionQuality::Low;
        settings.halfResolution = true;
    }
    RenderView view = SceneFixture::lookAt(position, target, up);
    fixture.addBox(view, Vec3(-50.0f, -0.1f, -50.0f), Vec3(50.0f, 0.0f, 50.0f));
    const OcclusionImage image = fixture.occlusionOf(view, settings);
    // Everywhere, the edges of the image and the background above the horizon included.
    CHECK(smallestOf(image) >= 0.98f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: at the foot of a wall half of the light arrives")
{
    SceneFixture fixture;
    Vec3 position(0.0f);
    SUBCASE("from the front")
    {
        position = Vec3(0.0f, 1.0f, 1.2f);
    }
    SUBCASE("from a side")
    {
        position = Vec3(0.9f, 0.8f, 0.9f);
    }
    RenderView view = SceneFixture::lookAt(position, Vec3(0.0f, 0.2f, 0.2f), Vec3(0.0f, 1.0f, 0.0f));
    addFloorAndWall(fixture, view);

    for (const bool half : {false, true})
    {
        CAPTURE(half);
        AmbientOcclusionSettings settings = ultra();
        settings.halfResolution = half;
        const OcclusionImage image = fixture.occlusionOf(view, settings);
        // 4 mm from the edge, within the first pixel or so, on the floor and on the wall.
        const f32 floorFoot = occlusionAt(image, view, Vec3(0.0f, 0.0f, 0.004f));
        const f32 wallFoot = occlusionAt(image, view, Vec3(0.0f, 0.004f, 0.0f));
        // At half resolution the window of the filter covers 6 x 6 pixels, and averages lighter points in.
        const f32 tolerance = half ? 0.1f : 0.05f;
        CHECK(std::abs(floorFoot - 0.5f) <= tolerance);
        CHECK(std::abs(wallFoot - 0.5f) <= tolerance);
        // Farther from the edge more light arrives, and beyond the radius all of it. At 10 cm the integral of
        // the method, with its falloff and with countless directions and steps, is 0.79.
        const f32 floorNear = occlusionAt(image, view, Vec3(0.0f, 0.0f, 0.1f));
        const f32 floorFar = occlusionAt(image, view, Vec3(0.0f, 0.0f, 0.3f));
        CHECK(std::abs(floorNear - 0.79f) <= 0.06f);
        CHECK(floorFar > floorNear + 0.1f);
        CHECK(occlusionAt(image, view, Vec3(0.0f, 0.0f, 1.1f * kRadius)) >= 0.98f);
        CHECK(occlusionAt(image, view, Vec3(0.0f, 1.1f * kRadius, 0.0f)) >= 0.98f);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: the qualities agree and the settings do what they say")
{
    SceneFixture fixture;
    RenderView view =
        SceneFixture::lookAt(Vec3(0.3f, 1.0f, 1.3f), Vec3(0.0f, 0.1f, 0.2f), Vec3(0.0f, 1.0f, 0.0f));
    addFloorAndWall(fixture, view);
    const Vec3 point(0.0f, 0.0f, 0.1f);
    const f32 reference = occlusionAt(fixture.occlusionOf(view, ultra()), view, point);
    CHECK(reference > 0.5f);
    CHECK(reference < 0.95f);

    for (const AmbientOcclusionQuality quality : kay::render::kAmbientOcclusionQualities)
    {
        const std::string name(kay::render::toString(quality));
        CAPTURE(name);
        AmbientOcclusionSettings settings = ultra();
        settings.quality = quality;
        CHECK(std::abs(occlusionAt(fixture.occlusionOf(view, settings), view, point) - reference) < 0.08f);
        settings.halfResolution = true;
        CHECK(std::abs(occlusionAt(fixture.occlusionOf(view, settings), view, point) - reference) < 0.08f);
    }

    // The intensity is an exponent; 0 turns the occlusion into 1.
    AmbientOcclusionSettings settings = ultra();
    settings.intensity = 2.0f;
    CHECK(occlusionAt(fixture.occlusionOf(view, settings), view, point) ==
          doctest::Approx(reference * reference).epsilon(0.01));
    settings.intensity = 0.0f;
    CHECK(smallestOf(fixture.occlusionOf(view, settings)) == 1.0f);

    // With a radius smaller than its distance from the wall, the point is in the open.
    settings = ultra();
    settings.radius = 0.08f;
    CHECK(occlusionAt(fixture.occlusionOf(view, settings), view, point) >= 0.98f);
    // With a larger one, more of the wall counts.
    settings.radius = 1.5f;
    CHECK(occlusionAt(fixture.occlusionOf(view, settings), view, point) < reference - 0.02f);

    // An image with odd sides, whose last column and row have half a block at half resolution.
    settings = ultra();
    const f32 odd = occlusionAt(fixture.occlusionOf(view, settings, 253), view, point);
    settings.halfResolution = true;
    CHECK(std::abs(occlusionAt(fixture.occlusionOf(view, settings, 253), view, point) - odd) < 0.05f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: the pattern of the directions does not show")
{
    // From the front the wall and the floor are the same all along their edge: so is the occlusion, and what
    // changes from a column to the next is the noise of the pattern that the filter must cancel.
    SceneFixture fixture;
    RenderView view =
        SceneFixture::lookAt(Vec3(0.0f, 1.0f, 1.2f), Vec3(0.0f, 0.2f, 0.2f), Vec3(0.0f, 1.0f, 0.0f));
    addFloorAndWall(fixture, view);
    for (const bool half : {false, true})
    {
        for (const AmbientOcclusionQuality quality : kay::render::kAmbientOcclusionQualities)
        {
            const std::string name(kay::render::toString(quality));
            CAPTURE(half);
            CAPTURE(name);
            AmbientOcclusionSettings settings = ultra();
            settings.quality = quality;
            settings.halfResolution = half;
            const OcclusionImage image = fixture.occlusionOf(view, settings);
            f32 largest = 0.0f;
            for (u32 y = 0; y < kSize; ++y)
            {
                const auto first = image.values.begin() + static_cast<std::ptrdiff_t>(y * kSize + kSize / 2);
                const auto [low, high] = std::minmax_element(first, first + 12);
                largest = std::max(largest, static_cast<f32>(*high - *low) / 255.0f);
            }
            CHECK(largest <= 0.02f);
        }
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: a far object occludes nothing behind it")
{
    // A post 1 m in front of a wall that the camera faces: on the screen its edges are against the wall, but
    // the distance between them is more than the radius.
    SceneFixture fixture;
    RenderView view =
        SceneFixture::lookAt(Vec3(0.0f, 1.5f, 3.0f), Vec3(0.0f, 1.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.addBox(view, Vec3(-10.0f, -10.0f, -0.1f), Vec3(10.0f, 10.0f, 0.0f));
    fixture.addBox(view, Vec3(-0.1f, -10.0f, 1.0f), Vec3(0.1f, 10.0f, 1.1f));
    for (const bool half : {false, true})
    {
        CAPTURE(half);
        AmbientOcclusionSettings settings = ultra();
        settings.halfResolution = half;
        CHECK(smallestOf(fixture.occlusionOf(view, settings)) >= 0.98f);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: the filter leaves a constant image as it is")
{
    FilterFixture fixture;
    const auto constant = [](u32, u32)
    {
        return u8{153};
    };
    const auto flat = [](u32, u32)
    {
        return 0.05f;
    };
    for (const u32 scale : {1u, 2u})
    {
        CAPTURE(scale);
        // Odd sides, so that at half resolution the last pixels have no second neighbor.
        const OcclusionImage image = fixture.filter(31, 17, scale, constant, flat);
        CHECK(countWrong(image, [](u32, u32) { return 153; }, 0) == 0u);
        // The intensity comes after the average: 0.6 squared.
        const OcclusionImage squared = fixture.filter(31, 17, scale, constant, flat, 2.0f);
        CHECK(countWrong(squared, [](u32, u32) { return 92; }, 0) == 0u);
        // Where nothing was drawn nothing is occluded.
        const OcclusionImage background =
            fixture.filter(31, 17, scale, constant, [](u32, u32) { return 0.0f; });
        CHECK(countWrong(background, [](u32, u32) { return 255; }, 0) == 0u);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: the filter averages the pattern of the first pass away")
{
    FilterFixture fixture;
    for (const u32 scale : {1u, 2u})
    {
        CAPTURE(scale);
        // On a surface that faces the camera, and on one so steep that each pixel is 3% closer than the one
        // before: the filter follows its plane.
        const OcclusionImage facing =
            fixture.filter(48, 36, scale, patternAt, [](u32, u32) { return 0.05f; });
        CHECK(countWrong(facing, [](u32, u32) { return 128; }, 1, 4) == 0u);
        const OcclusionImage steep =
            fixture.filter(48, 36, scale, patternAt, [](u32 x, u32 y)
                           { return 0.04f + 0.0015f * static_cast<f32>(x) - 0.0005f * static_cast<f32>(y); });
        CHECK(countWrong(steep, [](u32, u32) { return 128; }, 1, 4) == 0u);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::AmbientOcclusionPass: the filter does not mix surfaces across a jump of the depth")
{
    FilterFixture fixture;
    // Two surfaces that face the camera, 1 and 2 m away, side by side: the edge is at an odd column, so that
    // at half resolution it cuts the blocks of the source.
    constexpr u32 kEdge = 15;
    const auto depth = [](u32 x, u32)
    {
        return x < kEdge ? 0.1f : 0.05f;
    };
    for (const u32 scale : {1u, 2u})
    {
        CAPTURE(scale);
        const auto source = [scale](u32 x, u32)
        {
            return x * scale < kEdge ? u8{51} : u8{204};
        };
        const OcclusionImage image = fixture.filter(32, 16, scale, source, depth);
        CHECK(countWrong(image, [](u32 x, u32) { return x < kEdge ? 51 : 204; }, 0) == 0u);
    }
    checkNoMessages(*fixture.device);
}
