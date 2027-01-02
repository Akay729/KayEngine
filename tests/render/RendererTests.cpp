// SPDX-License-Identifier: MIT
// The standard frame of render::Renderer and the constants of the frame. The frame draws a cube, seen from a
// corner, into a 64x64 sRGB image of the test, in place of the backbuffer; the tests read the image back. The
// cube emits its own color, so that without lights and without ambient light, with an exposure of 1 and no
// tonemapping curve, it shows that color, as the frame built by hand from the passes does; the light the pass
// "Lighting" adds, the ambient occlusion, the exposure and the curves are checked on top of it. The constants
// of the frame are read on the GPU by tests/shaders/frame_test.slang. The lines of the debug drawing are
// drawn over the frame, hidden by the cube. The renderer's pipelines are rebuilt when their shader files
// change (F5), in a folder of the test.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "TonemapReference.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/DebugDrawPass.h"
#include "kay/render/ExposurePass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/ShadowPass.h"
#include "kay/render/TexturePool.h"
#include "kay/render/TonemapPass.h"
#include "kay/render/TransparentPass.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif
#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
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
using kay::render::DebugColor;
using kay::render::DebugDraw;
using kay::render::DebugDrawPass;
using kay::render::ExposureMode;
using kay::render::ExposureReading;
using kay::render::FrameConstantsBuffer;
using kay::render::FrameResult;
using kay::render::GBufferPass;
using kay::render::GBufferView;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::LightClustersPass;
using kay::render::LightingPass;
using kay::render::Renderer;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
using kay::render::RenderView;
using kay::render::ShadowPass;
using kay::render::TexturePool;
using kay::render::TonemapPass;
using kay::render::Tonemapper;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::Format;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureHandle;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;

constexpr u32 kSize = 64;
constexpr Format kOutputFormat = Format::Rgba8Srgb;
// Linear colors, and their sRGB bytes in the output.
constexpr std::array<f32, 3> kBackground = {0.25f, 0.5f, 0.75f};
constexpr std::array<u8, 3> kBackgroundBytes = {137, 188, 225};
constexpr std::array<f32, 4> kCubeColor = {0.5f, 0.25f, 1.0f, 1.0f};
constexpr std::array<u8, 3> kCubeBytes = {188, 137, 255};
constexpr f32 kCubeRoughness = 0.8f;
// The exposure value at which the image takes the luminances as they are: 1 / (1.2 × 2^EV) is 1.
constexpr f32 kNeutralEv100 = -0.26303441f;

using Pixels = std::vector<std::byte>; // the output, RGBA8 sRGB, row by row

[[nodiscard]] std::optional<Device> createTestDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// The cube of assets::makeCube, one meter wide, with a material of one color, which it also emits.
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
    material.baseColorFactor = kCubeColor;
    material.metallicFactor = 0.0f;
    material.roughnessFactor = kCubeRoughness;
    material.emissiveFactor = {kCubeColor[0], kCubeColor[1], kCubeColor[2]};
    return asset;
}

// The cube at the origin, seen from a corner: it covers the middle of the image, and the background its
// corners.
[[nodiscard]] RenderView cubeView(u32 mesh)
{
    RenderView view;
    view.camera.position = Vec3(1.6f, 1.3f, 2.4f);
    view.camera.view = glm::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
    view.camera.nearPlane = 0.1f;
    view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
    view.instances.push_back(kay::render::RenderInstance{mesh, Mat4(1.0f)});
    view.background = Vec3(kBackground[0], kBackground[1], kBackground[2]);
    return view;
}

// The device, the cube on it, the output image and the renderer, destroyed in the reverse order. `capture` is
// RendererDesc::capture.
struct RendererFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    DebugDraw* debugDraw = nullptr; // given to addFrame
    kay::render::GraphRecording recording;
    std::vector<u32> passParts; // RenderGraph::passParts of the last drawFrame

    explicit RendererFixture(bool capture = false)
    {
        device = createTestDevice();
        REQUIRE(device.has_value());
        assets.emplace(*device);
        const std::optional<u32> mesh = assets->addAsset(cubeAsset());
        REQUIRE(mesh.has_value());
        view = cubeView(*mesh);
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
        desc.capture = capture;
        renderer = Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        renderer->declarePasses(settings);
        // No lights in the view and no ambient light, and colors that go from hdr to the output as they are:
        // the cube shows the color it emits.
        settings.ambientLuminance = 0.0f;
        settings.exposure.mode = ExposureMode::Manual;
        settings.exposure.ev100 = kNeutralEv100;
        settings.tonemapper = Tonemapper::None;
        settings.dithering = false;
        // Exact pixels: without the jitter and the blending of the TAA.
        settings.antiAliasing = kay::render::AntiAliasing::None;
    }
};

// Executes `graph`, which ends in `output`, and reads `output` back.
[[nodiscard]] Pixels execute(Device& device, RenderGraph& graph, TexturePool& pool, TextureHandle output,
                             const kay::render::GraphRecording& recording = {})
{
    bool executed = false;
    REQUIRE(device.submitImmediate(
        [&](CommandList& commands)
        {
            // The graph imports the output in this state.
            commands.transition(output, TextureState::ColorAttachment);
            executed = graph.execute(pool, commands, recording);
        }));
    REQUIRE(executed);
    std::optional<Pixels> pixels = device.readTexture(output, 0);
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == usize{kSize} * kSize * 4);
    return std::move(*pixels);
}

// The frame of the renderer, with the settings of the fixture. `result` gets what addFrame returned, `image`
// the pixels of FrameResult::image, RGBA16F, `passes` the names of the passes and `capture` the pixels of
// FrameResult::capture, when they are given.
[[nodiscard]] Pixels drawFrame(RendererFixture& fixture, FrameResult* result = nullptr,
                               std::vector<std::byte>* image = nullptr,
                               std::vector<std::string>* passes = nullptr, Pixels* capture = nullptr)
{
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;
    const GraphTexture output =
        graph.importTexture(fixture.output, TextureState::ColorAttachment, "test: output");
    const std::optional<FrameResult> frame = fixture.renderer->addFrame(
        graph, {output, {kSize, kSize}}, fixture.view, *fixture.assets, fixture.settings, fixture.debugDraw);
    REQUIRE(frame.has_value());
    Pixels pixels = execute(device, graph, pool, fixture.output, fixture.recording);
    fixture.passParts.clear();
    for (u32 pass = 0; pass < graph.passCount(); ++pass)
    {
        fixture.passParts.push_back(graph.passParts(pass));
    }
    if (result != nullptr)
    {
        *result = *frame;
    }
    if (image != nullptr)
    {
        std::optional<std::vector<std::byte>> bytes = device.readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        *image = std::move(*bytes);
    }
    if (capture != nullptr)
    {
        REQUIRE(frame->capture.isValid());
        std::optional<Pixels> bytes = device.readTexture(graph.texture(frame->capture), 0);
        REQUIRE(bytes.has_value());
        *capture = std::move(*bytes);
    }
    if (passes != nullptr)
    {
        passes->clear();
        for (u32 pass = 0; pass < graph.passCount(); ++pass)
        {
            passes->emplace_back(graph.passName(pass));
        }
    }
    return pixels;
}

// The color of the middle pixel of FrameResult::image, as drawFrame read it.
[[nodiscard]] std::array<f32, 4> middleOf(const std::vector<std::byte>& image)
{
    REQUIRE(image.size() == usize{kSize} * kSize * 8);
    std::array<kay::u16, 4> halves{};
    std::memcpy(halves.data(), image.data() + (usize{kSize / 2} * kSize + kSize / 2) * 8, 8);
    std::array<f32, 4> color{};
    for (usize channel = 0; channel < 4; ++channel)
    {
        color[channel] = kay::math::halfToFloat(halves[channel]);
    }
    return color;
}

// The same frame built by hand from the passes, without ambient occlusion: the pass "GBuffer" draws the view,
// "Lighting" adds the ambient light of the fixture's settings, and "Tonemap" copies hdr onto the output.
[[nodiscard]] Pixels drawByHand(RendererFixture& fixture)
{
    Device& device = *fixture.device;
    std::optional<FrameConstantsBuffer> frameConstants = FrameConstantsBuffer::create(device);
    REQUIRE(frameConstants.has_value());
    const std::optional<std::vector<std::byte>> gbufferShader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "gbuffer.spv");
    const std::optional<std::vector<std::byte>> tonemapShader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "tonemap.spv");
    const std::optional<std::vector<std::byte>> lightingShader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "lighting.spv");
    const std::optional<std::vector<std::byte>> lightingVertexShader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "lighting_vertex.spv");
    REQUIRE(gbufferShader.has_value());
    REQUIRE(tonemapShader.has_value());
    REQUIRE(lightingShader.has_value());
    REQUIRE(lightingVertexShader.has_value());
    kay::render::GBufferPassDesc gbufferDesc;
    gbufferDesc.shader = *gbufferShader;
    std::optional<GBufferPass> gbufferPass = GBufferPass::create(device, gbufferDesc);
    REQUIRE(gbufferPass.has_value());
    kay::render::LightingPassDesc lightingDesc;
    lightingDesc.shader = *lightingShader;
    lightingDesc.vertexShader = *lightingVertexShader;
    std::optional<LightingPass> lightingPass = LightingPass::create(device, lightingDesc);
    REQUIRE(lightingPass.has_value());
    kay::render::TonemapPassDesc tonemapDesc;
    tonemapDesc.shader = *tonemapShader;
    tonemapDesc.outputFormat = kOutputFormat;
    const std::optional<TonemapPass> tonemapPass = TonemapPass::create(device, tonemapDesc);
    REQUIRE(tonemapPass.has_value());

    TexturePool pool(device);
    RenderGraph graph;
    const GraphTexture output =
        graph.importTexture(fixture.output, TextureState::ColorAttachment, "test: output");
    const kay::render::GBufferTargets gbuffer = kay::render::createGBufferTargets(graph, {kSize, kSize});
    const u64 constants = frameConstants->write(fixture.view.camera, gbuffer.size, 0);
    kay::render::GBufferPassParams params;
    params.background = {kBackground[0], kBackground[1], kBackground[2], 1.0f};
    kay::render::FrameGeometry geometry(device);
    REQUIRE(geometry.update(fixture.view, *fixture.assets));
    gbufferPass->addPass(graph, gbuffer, constants, geometry, *fixture.assets, params);
    kay::render::LightingParams lightingParams;
    lightingParams.ambientLuminance = fixture.settings.ambientLuminance;
    lightingPass->addPass(graph, gbuffer, constants, fixture.view.lights, lightingParams);
    kay::render::TonemapParams tonemapParams;
    tonemapParams.exposure = kay::render::exposureFromEv100(kNeutralEv100);
    tonemapPass->addPass(graph, gbuffer.hdr, {kSize, kSize}, output, {kSize, kSize}, tonemapParams);
    return execute(device, graph, pool, fixture.output);
}

// The RGB bytes of pixel (x, y).
[[nodiscard]] std::array<u8, 3> pixelAt(const Pixels& pixels, u32 x, u32 y)
{
    const usize offset = (usize{y} * kSize + x) * 4;
    return {std::to_integer<u8>(pixels[offset]), std::to_integer<u8>(pixels[offset + 1]),
            std::to_integer<u8>(pixels[offset + 2])};
}

void checkPixel(const Pixels& pixels, u32 x, u32 y, const std::array<u8, 3>& expected)
{
    CAPTURE(x);
    CAPTURE(y);
    const std::array<u8, 3> actual = pixelAt(pixels, x, y);
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(std::abs(int{actual[channel]} - int{expected[channel]}) <= 1);
    }
}

// The number of pixels whose bytes are `expected`, within 1.
[[nodiscard]] u32 countPixels(const Pixels& pixels, const std::array<u8, 3>& expected)
{
    u32 count = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const std::array<u8, 3> actual = pixelAt(pixels, x, y);
            bool same = true;
            for (usize channel = 0; channel < 3; ++channel)
            {
                same = same && std::abs(int{actual[channel]} - int{expected[channel]}) <= 1;
            }
            count += same ? 1u : 0u;
        }
    }
    return count;
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// Mirror of the push constants of tests/shaders/frame_test.slang: 16 bytes.
struct FrameTestConstants
{
    u64 frame = 0;  // FrameConstantsBuffer::write
    u64 values = 0; // Device::bufferAddress of kFrameTestValues u32
};
constexpr usize kFrameTestValues = 6 * 16 + 3 + 1 + 2 + 1 + 2 * 16 + 2;

// Element (row, column) of the matrix that starts at `values[first]`, as frame_test.slang wrote it.
[[nodiscard]] Mat4 matrixAt(const std::vector<u32>& values, usize first)
{
    Mat4 matrix(0.0f);
    for (usize row = 0; row < 4; ++row)
    {
        for (usize column = 0; column < 4; ++column)
        {
            // GLM indexes a column first.
            matrix[static_cast<Mat4::length_type>(column)][static_cast<Mat4::length_type>(row)] =
                std::bit_cast<f32>(values[first + row * 4 + column]);
        }
    }
    return matrix;
}

void checkIdentity(const Mat4& matrix)
{
    for (Mat4::length_type column = 0; column < 4; ++column)
    {
        for (Mat4::length_type row = 0; row < 4; ++row)
        {
            CAPTURE(column);
            CAPTURE(row);
            CHECK(matrix[column][row] ==
                  doctest::Approx(column == row ? 1.0f : 0.0f).epsilon(1e-4).scale(1.0));
        }
    }
}

} // namespace

TEST_CASE("render::FrameConstantsBuffer: the shaders read the camera and the image of the frame")
{
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    std::optional<FrameConstantsBuffer> frameConstants = FrameConstantsBuffer::create(*device);
    REQUIRE(frameConstants.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "frame_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.debugName = "test: frame constants";
    const PipelineHandle pipeline = device->createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());
    kay::rhi::BufferDesc valuesDesc;
    valuesDesc.size = kFrameTestValues * sizeof(u32);
    valuesDesc.debugName = "test: frame values";
    const kay::rhi::BufferHandle valuesBuffer = device->createBuffer(valuesDesc);
    REQUIRE(valuesBuffer.isValid());

    kay::render::RenderCamera camera;
    camera.position = Vec3(1.0f, 2.0f, 3.0f);
    camera.view = glm::lookAt(camera.position, Vec3(0.0f, 0.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    camera.nearPlane = 0.05f;
    camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(70.0f), 16.0f / 9.0f, 0.05f);
    const u64 address = frameConstants->write(camera, {640, 360}, 7);
    CHECK(address != 0);

    // What the shader reads at `frameAddress`.
    const auto readOnGpu = [&](u64 frameAddress)
    {
        FrameTestConstants constants;
        constants.frame = frameAddress;
        constants.values = device->bufferAddress(valuesBuffer);
        REQUIRE(device->submitImmediate(
            [&](CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.dispatch(1);
            }));
        std::vector<std::byte> bytes(kFrameTestValues * sizeof(u32));
        REQUIRE(device->readBuffer(valuesBuffer, 0, bytes));
        std::vector<u32> read(kFrameTestValues);
        std::memcpy(read.data(), bytes.data(), bytes.size());
        return read;
    };
    const std::vector<u32> values = readOnGpu(address);

    // The matrices arrive as the CPU wrote them, every element in its place.
    const Mat4 viewFromWorld = matrixAt(values, 0);
    const Mat4 clipFromView = matrixAt(values, 16);
    const Mat4 clipFromWorld = matrixAt(values, 32);
    const Mat4 worldFromView = matrixAt(values, 48);
    const Mat4 viewFromClip = matrixAt(values, 64);
    const Mat4 worldFromClip = matrixAt(values, 80);
    CHECK(viewFromWorld == camera.view);
    CHECK(clipFromView == camera.projection);
    CHECK(clipFromWorld == camera.projection * camera.view);
    // The inverses undo their matrices.
    checkIdentity(worldFromView * viewFromWorld);
    checkIdentity(viewFromClip * clipFromView);
    checkIdentity(worldFromClip * clipFromWorld);
    CHECK(std::bit_cast<f32>(values[96]) == 1.0f);
    CHECK(std::bit_cast<f32>(values[97]) == 2.0f);
    CHECK(std::bit_cast<f32>(values[98]) == 3.0f);
    CHECK(std::bit_cast<f32>(values[99]) == 0.05f);
    CHECK(values[100] == 640u);
    CHECK(values[101] == 360u);
    CHECK(values[102] == 7u);
    // Without the jitter and without a frame before, the true matrix is the same and the camera stood still.
    CHECK(matrixAt(values, 103) == clipFromWorld);
    CHECK(matrixAt(values, 119) == clipFromWorld);
    CHECK(std::bit_cast<f32>(values[135]) == 0.0f);
    CHECK(std::bit_cast<f32>(values[136]) == 0.0f);

    // With the jitter and the camera of the frame before. Each frame in flight has its buffer: this write
    // goes to another one, the next one back to the first.
    const Mat4 previous = camera.projection *
                          glm::lookAt(Vec3(1.5f, 2.0f, 3.0f), Vec3(0.0f, 0.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    camera.previousClipFromWorld = previous;
    const kay::math::Vec2 jitter(0.25f, -0.375f);
    const u64 jitteredAddress = frameConstants->write(camera, {640, 360}, 8, jitter);
    CHECK(jitteredAddress != address);
    const std::vector<u32> jittered = readOnGpu(jitteredAddress);
    const Mat4 jitteredProjection = kay::render::jitterProjection(camera.projection, jitter, {640, 360});
    CHECK(matrixAt(jittered, 16) == jitteredProjection);
    CHECK(matrixAt(jittered, 32) == jitteredProjection * camera.view);
    checkIdentity(matrixAt(jittered, 64) * matrixAt(jittered, 16));
    checkIdentity(matrixAt(jittered, 80) * matrixAt(jittered, 32));
    CHECK(matrixAt(jittered, 103) == camera.projection * camera.view);
    CHECK(matrixAt(jittered, 119) == previous);
    CHECK(std::bit_cast<f32>(jittered[135]) == 0.25f);
    CHECK(std::bit_cast<f32>(jittered[136]) == -0.375f);
    CHECK(jittered[102] == 8u);
    CHECK(frameConstants->write(camera, {640, 360}, 9) == address);

    device->destroyPipeline(pipeline);
    device->destroyBuffer(valuesBuffer);
    checkNoMessages(*device);
}

TEST_CASE("render::Renderer: the standard frame of a cube")
{
    RendererFixture fixture;
    REQUIRE(fixture.settings.passes.size() == 7);
    CHECK(fixture.settings.passes[0].name == GBufferPass::kName);
    CHECK(fixture.settings.passes[1].name == ShadowPass::kName);
    CHECK(fixture.settings.passes[2].name == AmbientOcclusionPass::kName);
    CHECK(fixture.settings.passes[3].name == LightClustersPass::kName);
    CHECK(fixture.settings.passes[4].name == LightingPass::kName);
    CHECK(fixture.settings.passes[5].name == kay::render::TransparentPass::kName);
    CHECK(fixture.settings.passes[6].name == DebugDrawPass::kName);

    FrameResult result;
    std::vector<std::byte> image;
    const Pixels pixels = drawFrame(fixture, &result, &image);
    CHECK(fixture.renderer->drawCount() == 1);
    CHECK(fixture.renderer->culledCount() == 0);
    CHECK(fixture.renderer->skippedInstances() == 0);
    CHECK(result.imageSize.width == kSize);
    CHECK(result.imageSize.height == kSize);
    // The cube in the middle, with the color it emits, and the background in the corners.
    checkPixel(pixels, kSize / 2, kSize / 2, kCubeBytes);
    checkPixel(pixels, 0, 0, kBackgroundBytes);
    checkPixel(pixels, kSize - 1, kSize - 1, kBackgroundBytes);
    // The frame's image, hdr, can be read back (RendererDesc::extraUsage): the linear color of the cube.
    const std::array<f32, 4> middle = middleOf(image);
    for (usize channel = 0; channel < 4; ++channel)
    {
        CAPTURE(channel);
        CHECK(middle[channel] == doctest::Approx(kCubeColor[channel]).epsilon(0.002));
    }
    // The image of the capture is there only when the program asks for it.
    CHECK_FALSE(result.capture.isValid());

    SUBCASE("the same pixels as the frame built by hand from the passes")
    {
        CHECK(drawByHand(fixture) == pixels);
    }
    SUBCASE("with the pass GBuffer off only the background is left")
    {
        fixture.settings.setPassEnabled(GBufferPass::kName, false);
        CHECK(countPixels(drawFrame(fixture), kBackgroundBytes) == kSize * kSize);
        CHECK(fixture.renderer->drawCount() == 0);
    }
    SUBCASE("a view of the G-buffer shows its target, black where nothing was drawn")
    {
        // The roughness, 0.8, as the gray the screen shows: neither the exposure nor the curve nor the
        // dithering touch it.
        fixture.settings.gbufferView = GBufferView::Roughness;
        fixture.settings.exposure.mode = ExposureMode::Automatic;
        fixture.settings.exposure.compensation = 2.0f;
        fixture.settings.tonemapper = Tonemapper::Aces;
        fixture.settings.dithering = true;
        std::vector<std::string> passes;
        const Pixels view = drawFrame(fixture, nullptr, nullptr, &passes);
        checkPixel(view, kSize / 2, kSize / 2, {204, 204, 204});
        checkPixel(view, 0, 0, {0, 0, 0});
        CHECK((passes == std::vector<std::string>{"GBuffer", "AmbientOcclusionDepth", "AmbientOcclusion",
                                                  "AmbientOcclusionFilter", "AmbientOcclusionUpsample",
                                                  "Lighting", "GBufferView", "Tonemap"}));
        CHECK_FALSE(fixture.renderer->exposure().has_value());
    }
    SUBCASE("the light the materials emit is scaled by the settings")
    {
        fixture.settings.emissiveScale = 0.5f;
        checkPixel(drawFrame(fixture, nullptr, &image), kSize / 2, kSize / 2, {137, 99, 188});
        CHECK(middleOf(image)[2] == doctest::Approx(0.5f * kCubeColor[2]).epsilon(0.002));
        // The background is not a material.
        checkPixel(drawFrame(fixture), 0, 0, kBackgroundBytes);
    }
    SUBCASE("at half resolution the image is stretched over the whole output")
    {
        fixture.settings.resolutionScale = 0.5f;
        const Pixels half = drawFrame(fixture, &result);
        CHECK(result.imageSize.width == kSize / 2);
        CHECK(result.imageSize.height == kSize / 2);
        checkPixel(half, kSize / 2, kSize / 2, kCubeBytes);
        checkPixel(half, 0, 0, kBackgroundBytes);
        checkPixel(half, kSize - 1, kSize - 1, kBackgroundBytes);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: at 200% every pixel of the output is the average of 4 of the 3D image")
{
    RendererFixture fixture;
    const Pixels jagged = drawFrame(fixture);
    fixture.settings.resolutionScale = 2.0f;
    FrameResult result;
    std::vector<std::byte> image;
    const Pixels smooth = drawFrame(fixture, &result, &image);
    CHECK(result.imageSize.width == 2 * kSize);
    CHECK(result.imageSize.height == 2 * kSize);
    REQUIRE(image.size() == usize{4} * kSize * kSize * 8);
    const auto texel = [&image](u32 x, u32 y)
    {
        std::array<kay::u16, 4> halves{};
        std::memcpy(halves.data(), image.data() + (usize{y} * 2 * kSize + x) * 8, 8);
        return Vec3(kay::math::halfToFloat(halves[0]), kay::math::halfToFloat(halves[1]),
                    kay::math::halfToFloat(halves[2]));
    };
    u32 wrong = 0;
    u32 between = 0; // with a color that is neither of the cube nor of the background
    u32 jaggedBetween = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            Vec3 sum(0.0f);
            f32 total = 0.0f;
            for (u32 i = 0; i < 4; ++i)
            {
                // The exposure of the fixture is 1: a texel counts the less the brighter it is.
                const Vec3 color = texel(2 * x + i % 2, 2 * y + i / 2);
                const f32 weight = 1.0f / (1.0f + glm::dot(color, Vec3(0.2126f, 0.7152f, 0.0722f)));
                sum += color * weight;
                total += weight;
            }
            const std::array<u8, 3> actual = pixelAt(smooth, x, y);
            for (Vec3::length_type channel = 0; channel < 3; ++channel)
            {
                const double expected =
                    kay::tests::tonemap::srgbSteps(static_cast<double>(sum[channel] / total));
                wrong += std::abs(actual[static_cast<usize>(channel)] - expected) < 0.75 ? 0u : 1u;
            }
            const auto isNear = [](const std::array<u8, 3>& pixel, const std::array<u8, 3>& color)
            {
                return std::abs(pixel[0] - color[0]) <= 2 && std::abs(pixel[1] - color[1]) <= 2 &&
                       std::abs(pixel[2] - color[2]) <= 2;
            };
            const auto isBetween = [&](const std::array<u8, 3>& pixel)
            {
                return isNear(pixel, kCubeBytes) || isNear(pixel, kBackgroundBytes) ? 0u : 1u;
            };
            between += isBetween(actual);
            jaggedBetween += isBetween(pixelAt(jagged, x, y));
        }
    }
    CHECK(wrong == 0u);
    CHECK(jaggedBetween == 0u);
    CHECK(between > kSize / 2); // along the sides of the cube that cross the middle of a pixel
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: after some frames at 200% the video memory goes back to what it was")
{
    RendererFixture fixture;
    fixture.settings.antiAliasing = kay::render::AntiAliasing::Taa; // which keeps images between frames too
    TexturePool pool(*fixture.device);
    const auto draw = [&](f32 scale, u32 frames)
    {
        fixture.settings.resolutionScale = scale;
        for (u32 frame = 0; frame < frames; ++frame)
        {
            RenderGraph graph;
            const GraphTexture output =
                graph.importTexture(fixture.output, TextureState::ColorAttachment, "test: output");
            REQUIRE(fixture.renderer
                        ->addFrame(graph, {output, {kSize, kSize}}, fixture.view, *fixture.assets,
                                   fixture.settings, nullptr)
                        .has_value());
            static_cast<void>(execute(*fixture.device, graph, pool, fixture.output));
        }
        return pool.pixelBytes();
    };
    constexpr u32 kFrames = TexturePool::kMaxIdleExecutions + 2;
    const kay::u64 before = draw(1.0f, kFrames);
    CHECK(draw(2.0f, kFrames) > 3 * before);
    CHECK(draw(1.0f, kFrames) == before);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: the dynamic resolution uses a part of the images, and creates none")
{
    using kay::render::AntiAliasing;
    AntiAliasing antiAliasing = AntiAliasing::None;
    SUBCASE("without antialiasing") {}
    SUBCASE("MSAA")
    {
        antiAliasing = AntiAliasing::Msaa;
    }
    SUBCASE("FXAA")
    {
        antiAliasing = AntiAliasing::Fxaa;
    }
    SUBCASE("SMAA")
    {
        antiAliasing = AntiAliasing::Smaa;
    }
    SUBCASE("TAA")
    {
        antiAliasing = AntiAliasing::Taa;
    }
    SUBCASE("FSR 3.1")
    {
        antiAliasing = AntiAliasing::Fsr3;
    }
    SUBCASE("SGSR 2")
    {
        antiAliasing = AntiAliasing::Sgsr2;
    }
    const bool temporal = kay::render::isTemporal(antiAliasing);
    RendererFixture fixture;
    fixture.settings.antiAliasing = antiAliasing;
    fixture.settings.ambientLuminance = 0.5f; // so that the ambient occlusion shows
    DebugDraw debugDraw;
    fixture.debugDraw = &debugDraw;
    TexturePool pool(*fixture.device);
    FrameResult result;
    const auto draw = [&]
    {
        debugDraw.line(Vec3(-1.0f, -0.4f, 0.0f), Vec3(1.0f, 0.6f, 0.3f), DebugColor{200, 100, 50});
        RenderGraph graph;
        const GraphTexture output =
            graph.importTexture(fixture.output, TextureState::ColorAttachment, "test: output");
        const std::optional<FrameResult> frame =
            fixture.renderer->addFrame(graph, {output, {kSize, kSize}}, fixture.view, *fixture.assets,
                                       fixture.settings, fixture.debugDraw);
        REQUIRE(frame.has_value());
        result = *frame;
        CHECK((fixture.renderer->imageSize() == result.imageSize));
        return execute(*fixture.device, graph, pool, fixture.output);
    };
    // White everywhere: what the smaller images leave outside is the worst there can be.
    fixture.view.background = Vec3(1000.0f);
    static_cast<void>(draw());
    fixture.view.background = Vec3(kBackground[0], kBackground[1], kBackground[2]);
    CHECK(result.imageSize.width == kSize);
    const u32 textures = pool.textureCount();
    const kay::u64 bytes = pool.pixelBytes();
    std::vector<Pixels> dynamic;
    constexpr std::array<f32, 3> kScales = {0.5f, 0.75f, 0.9f};
    for (const f32 scale : kScales)
    {
        fixture.settings.dynamicResolution.forcedScale = scale;
        fixture.view.cameraCut = true; // the history starts over
        dynamic.push_back(draw());
        CHECK(result.imageSize.width < kSize);
        CHECK(result.imageSize.width % 2 == 0);
        CHECK(result.shownSize.width == (temporal ? kSize : result.imageSize.width));
        CHECK(pool.textureCount() == textures);
        CHECK(pool.pixelBytes() == bytes);
    }
    // The same images as with textures of just that size. The filter of the ambient occlusion repeats other
    // pixels at the right and bottom edges, and the jitter of the temporal ones goes on.
    fixture.settings.dynamicResolution.enabled = false;
    for (usize i = 0; i < kScales.size() && !temporal; ++i)
    {
        CAPTURE(kScales[i]);
        fixture.settings.resolutionScale =
            static_cast<f32>(2 * std::lround(0.5f * kScales[i] * static_cast<f32>(kSize))) /
            static_cast<f32>(kSize);
        const Pixels fixed = draw();
        u32 different = 0;
        for (usize byte = 0; byte < fixed.size(); ++byte)
        {
            const int difference =
                std::abs(std::to_integer<int>(fixed[byte]) - std::to_integer<int>(dynamic[i][byte]));
            different += difference > 1 ? 1u : 0u;
        }
        CHECK(different == 0u);
    }
    for (const Pixels& pixels : dynamic)
    {
        checkPixel(pixels, 0, 0, kBackgroundBytes);
        checkPixel(pixels, kSize - 1, 0, kBackgroundBytes);
        checkPixel(pixels, 0, kSize - 1, kBackgroundBytes);
        checkPixel(pixels, kSize - 1, kSize - 1, kBackgroundBytes);
    }
    fixture.debugDraw = nullptr;
    checkNoMessages(*fixture.device);
}

TEST_CASE(
    "render::Renderer: the pass Lighting adds the reflected light, and turned off leaves the emitted one")
{
    RendererFixture fixture;
    // The ambient light adds to the emitted color of the cube.
    fixture.settings.ambientLuminance = 0.5f;
    std::vector<std::byte> image;
    static_cast<void>(drawFrame(fixture, nullptr, &image));
    const std::array<f32, 4> ambient = middleOf(image);
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(ambient[channel] > kCubeColor[channel] + 0.05f);
    }
    CHECK(fixture.renderer->lightCount() == 0);
    CHECK(fixture.renderer->shadedLightCount() == 0);

    // A light from behind the camera adds more.
    kay::render::RenderLight light;
    light.type = kay::assets::LightType::Directional;
    light.direction = glm::normalize(-fixture.view.camera.position);
    light.intensity = 2.0f;
    fixture.view.lights.push_back(light);
    static_cast<void>(drawFrame(fixture, nullptr, &image));
    const std::array<f32, 4> lit = middleOf(image);
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(lit[channel] > ambient[channel] + 0.05f);
    }
    CHECK(fixture.renderer->lightCount() == 1);
    CHECK(fixture.renderer->shadedLightCount() == 1);

    // Turned off, hdr holds the emitted light alone, and no light is shaded.
    fixture.settings.setPassEnabled(LightingPass::kName, false);
    const Pixels pixels = drawFrame(fixture, nullptr, &image);
    const std::array<f32, 4> emitted = middleOf(image);
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(emitted[channel] == doctest::Approx(kCubeColor[channel]).epsilon(0.002));
    }
    checkPixel(pixels, kSize / 2, kSize / 2, kCubeBytes);
    CHECK(fixture.renderer->lightCount() == 1);
    CHECK(fixture.renderer->shadedLightCount() == 0);
    checkNoMessages(*fixture.device);
}

TEST_CASE(
    "render::Renderer: the pass LightClusters leaves the image as it is, and the view counts the lights")
{
    RendererFixture fixture;
    // Four lamps around the camera that reach the cube, one behind it that does not, and a sun.
    for (u32 i = 0; i < 6; ++i)
    {
        kay::render::RenderLight& light = fixture.view.lights.emplace_back();
        light.position = fixture.view.camera.position + Vec3(0.2f * static_cast<f32>(i), 0.0f, 0.0f);
        light.direction = glm::normalize(-fixture.view.camera.position);
        light.range = 50.0f;
        light.intensity = 0.5f;
    }
    fixture.view.lights[4].position = 3.0f * fixture.view.camera.position;
    fixture.view.lights[4].range = 0.5f;
    fixture.view.lights[5].type = kay::assets::LightType::Directional;
    std::vector<std::string> passes;
    const Pixels clustered = drawFrame(fixture, nullptr, nullptr, &passes);
    const auto clusters = std::ranges::find(passes, "LightClusters");
    REQUIRE(clusters != passes.end());
    CHECK(*(clusters + 1) == "Lighting");
    CHECK(fixture.renderer->shadedLightCount() == 6);
    // What the GPU counted comes back some frames later.
    for (u32 frame = 0; frame < kay::rhi::kFramesInFlight; ++frame)
    {
        static_cast<void>(drawFrame(fixture));
    }
    REQUIRE(fixture.renderer->lightClusters().has_value());
    CHECK(fixture.renderer->lightClusters()->most == 4);
    CHECK(fixture.renderer->lightClusters()->overflowed == 0);

    // Five lights in each pixel of the cube: a little after the green of 4. Then all six.
    fixture.settings.gbufferView = GBufferView::LightCount;
    const auto shownFor = [](f32 count)
    {
        // Between green, 4, and yellow, 16, the red grows as the logarithm; the screen shows it as it is.
        const f32 red = 0.5f * std::log2(count) - 1.0f;
        return std::array<u8, 3>{static_cast<u8>(red * 255.0f + 0.5f), 255, 0};
    };
    const Pixels five = drawFrame(fixture);
    checkPixel(five, kSize / 2, kSize / 2, shownFor(5.0f));
    checkPixel(five, 0, 0, {0, 0, 0});
    fixture.settings.setPassEnabled(LightClustersPass::kName, false);
    checkPixel(drawFrame(fixture), kSize / 2, kSize / 2, shownFor(6.0f));
    CHECK_FALSE(fixture.renderer->lightClusters().has_value());

    fixture.settings.gbufferView = GBufferView::Final;
    CHECK(drawFrame(fixture, nullptr, nullptr, &passes) == clustered);
    CHECK(std::ranges::find(passes, "LightClusters") == passes.end());
    checkNoMessages(*fixture.device);
}

// The pixel of the output where the camera of `view` sees `point`, as fractions: rows from the top.
[[nodiscard]] std::array<f32, 2> pixelOf(const RenderView& view, const Vec3& point)
{
    const kay::math::Vec4 clip = view.camera.projection * view.camera.view * kay::math::Vec4(point, 1.0f);
    return {(0.5f + 0.5f * clip.x / clip.w) * static_cast<f32>(kSize),
            (0.5f - 0.5f * clip.y / clip.w) * static_cast<f32>(kSize)};
}

// Whether a pixel of column `x`, within 2 rows of `y`, has the bytes of `color` (within 2: llvmpipe decodes
// sRGB with an approximation).
[[nodiscard]] bool columnHas(const Pixels& pixels, f32 x, f32 y, DebugColor color)
{
    const auto column = static_cast<u32>(x);
    const auto first = static_cast<u32>(std::max(0.0f, y - 2.0f));
    const auto last = static_cast<u32>(std::min(static_cast<f32>(kSize - 1), y + 2.0f));
    for (u32 row = first; row <= last; ++row)
    {
        const std::array<u8, 3> bytes = pixelAt(pixels, column, row);
        if (std::abs(int{bytes[0]} - int{color.red}) <= 2 &&
            std::abs(int{bytes[1]} - int{color.green}) <= 2 && std::abs(int{bytes[2]} - int{color.blue}) <= 2)
        {
            return true;
        }
    }
    return false;
}

TEST_CASE("render::Renderer: the lines of the debug drawing lie over the frame, behind the scene")
{
    RendererFixture fixture;
    DebugDraw debugDraw;
    fixture.debugDraw = &debugDraw;
    // The direction from the camera to the middle of the cube, and the one to the right of the image.
    const Vec3 camera = fixture.view.camera.position;
    const Vec3 right = glm::normalize(glm::cross(-camera, Vec3(0.0f, 1.0f, 0.0f)));
    constexpr DebugColor kFront{200, 100, 50};
    constexpr DebugColor kBack{40, 220, 90};
    // One line between the camera and the cube, a short one; one behind the cube, which crosses the image.
    const Vec3 front = camera * 0.7f;
    const Vec3 back = camera * -0.6f;
    debugDraw.line(front - right * 0.2f, front + right * 0.2f, kFront);
    debugDraw.line(back - right * 4.0f, back + right * 4.0f, kBack);
    std::vector<std::string> passes;
    const Pixels pixels = drawFrame(fixture, nullptr, nullptr, &passes);

    // Both lines cross the middle of the image, along a row.
    const std::array<f32, 2> middle = pixelOf(fixture.view, front);
    CHECK(std::abs(middle[0] - kSize / 2.0f) < 0.5f);
    CHECK(std::abs(pixelOf(fixture.view, back)[1] - middle[1]) < 0.5f);
    // The front line covers the cube, in its own color, which neither the exposure nor the curve changes.
    CHECK(columnHas(pixels, middle[0], middle[1], kFront));
    // The back line is hidden by the cube, and seen over the background at the sides.
    CHECK_FALSE(columnHas(pixels, middle[0] + 6.0f, middle[1], kBack));
    checkPixel(pixels, kSize / 2 + 6, kSize / 2, kCubeBytes);
    CHECK(columnHas(pixels, 1.0f, middle[1], kBack));
    CHECK(columnHas(pixels, kSize - 2.0f, middle[1], kBack));
    // The pass draws before "Tonemap", which lays the lines over the image.
    const auto debugPass = std::find(passes.begin(), passes.end(), DebugDrawPass::kName);
    REQUIRE(debugPass != passes.end());
    REQUIRE(debugPass + 1 != passes.end());
    CHECK(*(debugPass + 1) == TonemapPass::kName);

    // A line on the top of the cube is not hidden by the surface it lies on.
    debugDraw.line(Vec3(-0.5f, 0.5f, 0.0f), Vec3(0.5f, 0.5f, 0.0f), kFront);
    const Pixels onTop = drawFrame(fixture);
    const std::array<f32, 2> top = pixelOf(fixture.view, Vec3(0.0f, 0.5f, 0.0f));
    CHECK(columnHas(onTop, top[0], top[1], kFront));
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: the pass DebugDraw is in the frame only with lines, and can be turned off")
{
    RendererFixture fixture;
    std::vector<std::string> passes;
    const auto hasPass = [&passes]
    {
        return std::ranges::find(passes, DebugDrawPass::kName) != passes.end();
    };
    const Pixels without = drawFrame(fixture, nullptr, nullptr, &passes);
    CHECK_FALSE(hasPass());

    DebugDraw debugDraw;
    fixture.debugDraw = &debugDraw;
    CHECK(drawFrame(fixture, nullptr, nullptr, &passes) == without);
    CHECK_FALSE(hasPass());

    debugDraw.line(Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), DebugColor{255, 0, 255});
    CHECK(drawFrame(fixture, nullptr, nullptr, &passes) != without);
    CHECK(hasPass());
    // A line of one frame is gone in the next.
    CHECK(drawFrame(fixture, nullptr, nullptr, &passes) == without);
    CHECK_FALSE(hasPass());

    debugDraw.line(Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), DebugColor{255, 0, 255});
    fixture.settings.setPassEnabled(DebugDrawPass::kName, false);
    CHECK(drawFrame(fixture, nullptr, nullptr, &passes) == without);
    CHECK_FALSE(hasPass());
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: what the camera does not see is not drawn")
{
    RendererFixture fixture;
    // Two more cubes: one far behind the camera, one beside the first, cut by the left edge of the image.
    const u32 cube = fixture.view.instances.front().mesh;
    const auto add = [&fixture, cube](const Vec3& position)
    {
        fixture.view.instances.push_back(
            kay::render::RenderInstance{cube, glm::translate(Mat4(1.0f), position)});
    };
    add(3.0f * fixture.view.camera.position);
    add(Vec3(-1.6f, 0.0f, 1.0f));
    const Pixels culled = drawFrame(fixture);
    CHECK(fixture.renderer->drawCount() == 2);
    CHECK(fixture.renderer->culledCount() == 1);
    CHECK(fixture.renderer->cullingMilliseconds() > 0.0);

    // Turned off, every part is drawn, and the image is the same.
    fixture.settings.frustumCulling = false;
    CHECK(drawFrame(fixture) == culled);
    CHECK(fixture.renderer->drawCount() == 3);
    CHECK(fixture.renderer->culledCount() == 0);
    fixture.settings.frustumCulling = true;

    // Frozen, the culling keeps the view of the last frame while the camera turns around: the cube behind it,
    // which the camera now has in front, is still left out.
    const Mat4 before = fixture.view.camera.view;
    const Vec3& eye = fixture.view.camera.position;
    const Mat4 turned = kay::math::lookAt(eye, 2.0f * eye, Vec3(0.0f, 1.0f, 0.0f));
    static_cast<void>(drawFrame(fixture));
    fixture.settings.freezeCulling = true;
    fixture.view.camera.view = turned;
    const Pixels frozen = drawFrame(fixture);
    CHECK(fixture.renderer->drawCount() == 2);
    CHECK(fixture.renderer->culledCount() == 1);
    CHECK(countPixels(frozen, kBackgroundBytes) == kSize * kSize);
    // Back to the camera, the other two are the ones left out.
    fixture.settings.freezeCulling = false;
    const Pixels behind = drawFrame(fixture);
    CHECK(fixture.renderer->drawCount() == 1);
    CHECK(fixture.renderer->culledCount() == 2);
    checkPixel(behind, kSize / 2, kSize / 2, kCubeBytes);

    // Frozen from the first frame, it starts from the camera of that frame.
    fixture.settings.freezeCulling = true;
    fixture.view.camera.view = before;
    kay::render::RendererDesc desc;
    desc.shaderFolder = KAY_SHADER_DIR;
    desc.outputFormat = kOutputFormat;
    desc.extraUsage = TextureUsage::CopySource;
    fixture.renderer = Renderer::create(*fixture.device, desc);
    REQUIRE(fixture.renderer.has_value());
    CHECK(drawFrame(fixture) == culled);
    CHECK(fixture.renderer->culledCount() == 1);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: a mesh far away is drawn with fewer triangles and looks the same")
{
    // A sphere of many triangles in place of the cube, with the levels of detail that kay-cook gives it, and
    // a light that casts its shadow.
    const kay::assets::Mesh sphere = kay::assets::makeSphere(0.5f, 96, 48);
    kay::assets::SceneAsset asset = cubeAsset();
    kay::assets::SceneMesh& mesh = asset.meshes.front();
    mesh.vertices = sphere.vertices;
    mesh.indices.assign(sphere.indices.begin(), sphere.indices.end());
    mesh.parts.front().indexCount = static_cast<u32>(mesh.indices.size());
    kay::import::optimizeMesh(mesh);
    REQUIRE(mesh.parts.front().lodCount > 1);
    const u64 full = mesh.parts.front().indexCount / 3;

    RendererFixture fixture;
    const std::optional<u32> number = fixture.assets->addAsset(asset);
    REQUIRE(number.has_value());
    fixture.view.instances.front().mesh = *number;
    kay::render::RenderLight light;
    light.type = kay::assets::LightType::Spot;
    light.position = Vec3(0.0f, 3.0f, 0.0f);
    light.direction = Vec3(0.0f, -1.0f, 0.0f);
    light.outerConeAngle = kay::math::radians(30.0f);
    light.castsShadow = true;
    fixture.view.lights.push_back(light);
    // With more texels the shadow map would see the error of every level of this sphere.
    fixture.settings.shadow.resolution = 512;

    fixture.settings.levelsOfDetail = false;
    const Pixels exact = drawFrame(fixture);
    CHECK(fixture.renderer->triangleCount() == full);
    CHECK(fixture.renderer->shadowTriangleCount() == full);

    fixture.settings.levelsOfDetail = true;
    const Pixels simpler = drawFrame(fixture);
    const u64 triangles = fixture.renderer->triangleCount();
    CHECK(triangles < full);
    CHECK(fixture.renderer->shadowTriangleCount() < full);
    CHECK(fixture.renderer->drawCount() == 1);
    // Some pixels of the outline fall on the other side of it.
    usize different = 0;
    for (usize i = 0; i < exact.size(); i += 4)
    {
        const auto distance = [&](usize channel)
        {
            return std::abs(std::to_integer<int>(exact[i + channel]) -
                            std::to_integer<int>(simpler[i + channel]));
        };
        different += distance(0) > 4 || distance(1) > 4 || distance(2) > 4 ? 1u : 0u;
    }
    CHECK(different < kSize * kSize / 100);

    // The more error allowed, the fewer triangles, and frozen with the culling they do not change.
    fixture.settings.maxDetailError = 20.0f;
    static_cast<void>(drawFrame(fixture));
    CHECK(fixture.renderer->triangleCount() < triangles);
    fixture.settings.maxDetailError = 1.0f;
    static_cast<void>(drawFrame(fixture));
    fixture.settings.freezeCulling = true;
    fixture.view.instances.front().world = glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, 0.01f));
    fixture.view.camera.position *= 0.3f;
    static_cast<void>(drawFrame(fixture));
    CHECK(fixture.renderer->triangleCount() == triangles);
    fixture.settings.freezeCulling = false;
    static_cast<void>(drawFrame(fixture));
    CHECK(fixture.renderer->triangleCount() > triangles);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: the ambient occlusion dims the ambient light where objects touch")
{
    RendererFixture fixture;
    // The cube stands on a floor, made of the same cube.
    const u32 cube = fixture.view.instances.front().mesh;
    Mat4 floor = glm::translate(Mat4(1.0f), Vec3(0.0f, -0.55f, 0.0f));
    floor = glm::scale(floor, Vec3(6.0f, 0.1f, 6.0f));
    fixture.view.instances.push_back(kay::render::RenderInstance{cube, floor});
    fixture.settings.ambientLuminance = 0.5f;
    fixture.settings.ambientOcclusion.quality = kay::render::AmbientOcclusionQuality::Ultra;

    const auto red = [](const std::vector<std::byte>& image, const Vec3& point, const RenderView& view)
    {
        const glm::vec4 clip = view.camera.projection * view.camera.view * glm::vec4(point, 1.0f);
        const auto x = static_cast<usize>((clip.x / clip.w * 0.5f + 0.5f) * static_cast<f32>(kSize));
        const auto y = static_cast<usize>((0.5f - clip.y / clip.w * 0.5f) * static_cast<f32>(kSize));
        REQUIRE(x < kSize);
        REQUIRE(y < kSize);
        kay::u16 half = 0;
        std::memcpy(&half, image.data() + (y * kSize + x) * 8, 2);
        return kay::math::halfToFloat(half);
    };
    // On the floor, 3 cm in front of the cube, and 1 m away from it.
    const Vec3 corner(0.0f, -0.5f, 0.53f);
    const Vec3 open(0.0f, -0.5f, 1.5f);

    std::vector<std::byte> image;
    std::vector<std::string> passes;
    const Pixels occluded = drawFrame(fixture, nullptr, &image, &passes);
    CHECK((passes == std::vector<std::string>{"GBuffer", "AmbientOcclusionDepth", "AmbientOcclusion",
                                              "AmbientOcclusionFilter", "AmbientOcclusionUpsample",
                                              "Lighting", "Tonemap"}));
    const f32 cornerOccluded = red(image, corner, fixture.view);
    const f32 openOccluded = red(image, open, fixture.view);

    // Its view shows it: white in the open, gray near the cube.
    fixture.settings.gbufferView = GBufferView::AmbientOcclusion;
    static_cast<void>(drawFrame(fixture, nullptr, &image));
    CHECK(red(image, open, fixture.view) == 1.0f);
    CHECK(red(image, corner, fixture.view) < 0.6f);
    fixture.settings.gbufferView = GBufferView::Final;

    // Turned off, neither of its passes runs, and the frame is the one without it, pixel by pixel.
    fixture.settings.setPassEnabled(AmbientOcclusionPass::kName, false);
    const Pixels whole = drawFrame(fixture, nullptr, &image, &passes);
    CHECK((passes == std::vector<std::string>{"GBuffer", "Lighting", "Tonemap"}));
    CHECK(drawByHand(fixture) == whole);
    CHECK(whole != occluded);
    CHECK(cornerOccluded < red(image, corner, fixture.view) - 0.03f);
    CHECK(openOccluded == red(image, open, fixture.view));
    checkNoMessages(*fixture.device);
}

// The bytes of the output for the linear color `color`, which the exposure multiplies and the curve changes.
[[nodiscard]] std::array<u8, 3> finalBytes(const std::array<f32, 4>& color, double exposure,
                                           Tonemapper tonemapper)
{
    namespace tonemap = kay::tests::tonemap;
    const tonemap::DVec3 exposed =
        exposure * tonemap::DVec3(static_cast<double>(color[0]), static_cast<double>(color[1]),
                                  static_cast<double>(color[2]));
    const tonemap::DVec3 mapped = tonemapper == Tonemapper::PbrNeutral ? tonemap::pbrNeutral(exposed)
                                  : tonemapper == Tonemapper::Aces     ? tonemap::aces(exposed)
                                                                       : tonemap::none(exposed);
    std::array<u8, 3> bytes{};
    for (glm::length_t channel = 0; channel < 3; ++channel)
    {
        bytes[static_cast<usize>(channel)] =
            static_cast<u8>(std::lround(tonemap::srgbSteps(mapped[channel])));
    }
    return bytes;
}

TEST_CASE("render::Renderer: the exposure of the camera and of the settings, with the compensation")
{
    RendererFixture fixture;
    std::vector<std::string> passes;
    const auto middle = [&fixture, &passes](double exposure)
    {
        checkPixel(drawFrame(fixture, nullptr, nullptr, &passes), kSize / 2, kSize / 2,
                   finalBytes(kCubeColor, exposure, fixture.settings.tonemapper));
        // Neither mode measures the image.
        CHECK((passes == std::vector<std::string>{"GBuffer", "AmbientOcclusionDepth", "AmbientOcclusion",
                                                  "AmbientOcclusionFilter", "AmbientOcclusionUpsample",
                                                  "Lighting", "Tonemap"}));
    };
    // One EV less than the neutral one doubles the image, one more halves it.
    fixture.settings.exposure.ev100 = kNeutralEv100 + 1.0f;
    middle(0.5);
    REQUIRE(fixture.renderer->exposure().has_value());
    CHECK((*fixture.renderer->exposure() == ExposureReading{kNeutralEv100 + 1.0f, kNeutralEv100 + 1.0f, 0}));
    // The compensation goes the other way: 2 EV are four times as bright.
    fixture.settings.exposure.compensation = -1.0f;
    middle(0.25);
    fixture.settings.exposure.compensation = 2.0f;
    middle(2.0);
    CHECK(fixture.renderer->exposure()->ev100 == kNeutralEv100 + 1.0f); // without it

    // The camera's, with every curve.
    fixture.settings.exposure = {};
    fixture.settings.exposure.mode = ExposureMode::Camera;
    fixture.view.camera.ev100 = kNeutralEv100 - 1.0f;
    for (const Tonemapper tonemapper : kay::render::kTonemappers)
    {
        fixture.settings.tonemapper = tonemapper;
        middle(2.0);
    }
    CHECK(fixture.renderer->exposure()->ev100 == kNeutralEv100 - 1.0f);
    // A value out of range is brought back into it: no light reaches the image at the largest one.
    fixture.view.camera.ev100 = 1000.0f;
    checkPixel(drawFrame(fixture), kSize / 2, kSize / 2, {0, 0, 0});
    CHECK(fixture.renderer->exposure()->ev100 == kay::render::ExposureSettings::kMaxEv100);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: the automatic exposure measures the frame and follows it")
{
    RendererFixture fixture;
    fixture.settings.exposure = {};
    fixture.settings.exposure.mode = ExposureMode::Automatic;
    fixture.settings.exposure.minEv100 = kay::render::ExposureSettings::kMinEv100;
    // The background alone, gray.
    fixture.settings.setPassEnabled(GBufferPass::kName, false);
    fixture.view.background = Vec3(50.0f);
    std::vector<std::string> passes;
    const Pixels first = drawFrame(fixture, nullptr, nullptr, &passes);
    CHECK((passes == std::vector<std::string>{"GBuffer", "AmbientOcclusionDepth", "AmbientOcclusion",
                                              "AmbientOcclusionFilter", "AmbientOcclusionUpsample",
                                              "Lighting", "Exposure", "Tonemap"}));
    // The first frame is already exposed: the middle gray, within the width of a class of the histogram.
    constexpr double kMiddleGray = 0.18;
    const std::array<u8, 3> gray = finalBytes({1.0f, 1.0f, 1.0f, 1.0f}, kMiddleGray, Tonemapper::None);
    CHECK(std::abs(int{pixelAt(first, 5, 5)[0]} - int{gray[0]}) <= 3);
    // Its figures come some frames later.
    CHECK_FALSE(fixture.renderer->exposure().has_value());
    for (u32 frame = 0; frame < kay::rhi::kFramesInFlight; ++frame)
    {
        static_cast<void>(drawFrame(fixture));
    }
    const std::optional<ExposureReading> start = fixture.renderer->exposure();
    REQUIRE(start.has_value());
    CHECK(std::abs(start->ev100 - kay::render::ev100FromLuminance(50.0f)) <= 0.052f);
    CHECK(start->pixelCount == kSize * kSize / 4); // one pixel in four

    // A background 16 times as bright: without time the exposure stays, and the image gets brighter; a
    // second later it has followed most of the way, and the image is again close to the gray.
    fixture.view.background = Vec3(800.0f);
    const u8 still = pixelAt(drawFrame(fixture), 5, 5)[0];
    CHECK(still == 255);
    fixture.view.deltaSeconds = 1.0f;
    const u8 followed = pixelAt(drawFrame(fixture), 5, 5)[0];
    const double left = 4.0 * std::exp(-3.0); // EV: speedToLight is 3 per second
    const std::array<u8, 3> expected =
        finalBytes({1.0f, 1.0f, 1.0f, 1.0f}, std::exp2(left) * kMiddleGray, Tonemapper::None);
    CHECK(std::abs(int{followed} - int{expected[0]}) <= 4);

    // A frame without the pass, here the view of a target, and the exposure starts over: at once, without
    // time.
    fixture.view.deltaSeconds = 0.0f;
    fixture.view.background = Vec3(3.0f);
    fixture.settings.gbufferView = GBufferView::Depth;
    static_cast<void>(drawFrame(fixture));
    fixture.settings.gbufferView = GBufferView::Final;
    CHECK(std::abs(int{pixelAt(drawFrame(fixture), 5, 5)[0]} - int{gray[0]}) <= 3);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: the capture holds the same pixels as the output")
{
    RendererFixture fixture(true);
    // The settings of a program: the exposure of the GPU, a curve and the dithering.
    fixture.settings.exposure = {};
    fixture.settings.tonemapper = Tonemapper::PbrNeutral;
    fixture.settings.dithering = true;
    fixture.settings.resolutionScale = 0.5f;
    FrameResult result;
    std::vector<std::string> passes;
    Pixels capture;
    const Pixels pixels = drawFrame(fixture, &result, nullptr, &passes, &capture);
    CHECK(passes.back() == "Capture");
    CHECK(passes[passes.size() - 2] == "Tonemap");
    CHECK(capture.size() == pixels.size()); // as large as the output, whatever the resolution
    CHECK(capture == pixels);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: FXAA and SMAA smooth the finished image, and the debug drawing stays sharp")
{
    using kay::render::AntiAliasing;
    AntiAliasing filter = AntiAliasing::Fxaa;
    std::vector<std::string> expected = {"Tonemap", "FXAA", "Capture"};
    SUBCASE("FXAA") {}
    SUBCASE("SMAA")
    {
        filter = AntiAliasing::Smaa;
        expected = {"Tonemap", "SmaaEdges", "SmaaWeights", "SMAA", "Capture"};
    }
    RendererFixture fixture(true);
    // The cube is almost as bright as the background: for the other qualities its sides are no edges.
    fixture.settings.smaa.quality = kay::render::SmaaQuality::Ultra;
    fixture.settings.antiAliasing = AntiAliasing::None;
    std::vector<std::string> passes;
    Pixels capture;
    const Pixels jagged = drawFrame(fixture, nullptr, nullptr, &passes, &capture);
    CHECK(std::ranges::count(passes, expected[expected.size() - 2]) == 0);
    fixture.settings.antiAliasing = filter;
    const Pixels smooth = drawFrame(fixture, nullptr, nullptr, &passes, &capture);
    REQUIRE(passes.size() > expected.size());
    CHECK(std::ranges::equal(std::span(passes).last(expected.size()), expected));
    CHECK(capture == smooth);
    CHECK(smooth != jagged);
    checkPixel(smooth, kSize / 2, kSize / 2, kCubeBytes); // the middle of the cube is as it was

    // Over an empty background the lines are the only edges there are: their pixels are those without FXAA.
    DebugDraw debugDraw;
    fixture.debugDraw = &debugDraw;
    fixture.view.instances.clear();
    fixture.view.background = Vec3(0.2f);
    debugDraw.line(Vec3(-1.0f, -0.4f, 0.0f), Vec3(1.0f, 0.6f, 0.3f), DebugColor{200, 100, 50});
    const Pixels sharp = drawFrame(fixture);
    fixture.settings.antiAliasing = AntiAliasing::None;
    debugDraw.line(Vec3(-1.0f, -0.4f, 0.0f), Vec3(1.0f, 0.6f, 0.3f), DebugColor{200, 100, 50});
    CHECK(drawFrame(fixture) == sharp);
    fixture.debugDraw = nullptr;
    CHECK(drawFrame(fixture) != sharp);

    // A view of the G-buffer shows exact values.
    fixture.settings.antiAliasing = filter;
    fixture.settings.gbufferView = kay::render::GBufferView::Normal;
    static_cast<void>(drawFrame(fixture, nullptr, nullptr, &passes));
    CHECK(std::ranges::count(passes, expected[expected.size() - 2]) == 0);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: a frame recorded by several threads has the pixels of one recorded by one")
{
    RendererFixture fixture;
    // Many cubes one behind the other and side by side, some of them moving, in the light of a spot that
    // casts their shadows.
    fixture.settings.ambientLuminance = 0.1f;
    fixture.settings.frustumCulling = false;
    const u32 mesh = fixture.view.instances[0].mesh;
    fixture.view.instances.clear();
    for (u32 i = 0; i < 120; ++i)
    {
        const Vec3 place(-1.5f + 0.35f * static_cast<f32>(i % 10),
                         -1.0f + 0.4f * static_cast<f32>(i / 10 % 6), -1.5f * static_cast<f32>(i / 60));
        kay::render::RenderInstance instance{
            mesh, glm::scale(glm::translate(Mat4(1.0f), place), Vec3(0.2f + 0.001f * static_cast<f32>(i)))};
        if (i % 3 == 0)
        {
            instance.previousWorld = glm::translate(instance.world, Vec3(0.1f, 0.0f, 0.0f));
        }
        fixture.view.instances.push_back(instance);
    }
    kay::render::RenderLight spot;
    spot.type = kay::assets::LightType::Spot;
    spot.position = Vec3(1.0f, 3.0f, 3.0f);
    spot.direction = glm::normalize(-spot.position);
    spot.intensity = 50.0f;
    spot.castsShadow = true;
    fixture.view.lights.push_back(spot);
    SUBCASE("without antialiasing") {}
    SUBCASE("with the MSAA")
    {
        fixture.settings.antiAliasing = kay::render::AntiAliasing::Msaa;
    }
    SUBCASE("with the velocity")
    {
        fixture.settings.gbufferView = GBufferView::Velocity;
    }

    // The first frame has no exposure of the frame before, which weighs the samples of the MSAA: it differs
    // from the others.
    static_cast<void>(drawFrame(fixture));
    std::vector<std::string> passes;
    const Pixels expected = drawFrame(fixture, nullptr, nullptr, &passes);
    CHECK(std::all_of(fixture.passParts.begin(), fixture.passParts.end(),
                      [](u32 parts) { return parts == 1; }));
    CHECK(fixture.renderer->drawCount() == 120u);

    kay::JobSystemDesc desc;
    desc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
    REQUIRE(jobs.has_value());
    fixture.recording = {&*jobs, /*minDrawsPerPart=*/10};
    for (u32 run = 0; run < 5; ++run)
    {
        CHECK(drawFrame(fixture) == expected);
    }
    for (usize pass = 0; pass < passes.size(); ++pass)
    {
        CAPTURE(passes[pass]);
        const bool split = passes[pass] == GBufferPass::kName || passes[pass] == ShadowPass::kName;
        CHECK(fixture.passParts[pass] == (split ? 4u : 1u));
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::Renderer: its pipelines remember their shader files and F5 rebuilds them")
{
    // The renderer's shaders, copied into a folder of the test, where one of them then changes.
    const kay::tests::ScratchDirectory scratch("kay-renderer-tests");
    for (const char* name : {"gbuffer.spv",
                             "gbuffer_lightmaps.spv",
                             "ambient_occlusion.spv",
                             "light_clusters.spv",
                             "lighting.spv",
                             "lighting_vertex.spv",
                             "forward.spv",
                             "gbuffer_view.spv",
                             "lightmap_view.spv",
                             "exposure.spv",
                             "tonemap.spv",
                             "fxaa.spv",
                             "smaa.spv",
                             "debug_draw.spv",
                             "shadow.spv",
                             "taa.spv",
                             "fsr3_clear.spv",
                             "fsr3_prepare_inputs.spv",
                             "fsr3_luma_pyramid.spv",
                             "fsr3_shading_change_pyramid.spv",
                             "fsr3_shading_change.spv",
                             "fsr3_prepare_reactivity.spv",
                             "fsr3_luma_instability.spv",
                             "fsr3_accumulate.spv",
                             "sgsr2.spv"})
    {
        std::error_code error;
        std::filesystem::copy_file(std::filesystem::path(KAY_SHADER_DIR) / name, scratch.path() / name,
                                   error);
        REQUIRE_FALSE(error);
    }
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    kay::render::RendererDesc desc;
    desc.shaderFolder = scratch.path();
    desc.outputFormat = kOutputFormat;
    std::optional<Renderer> renderer = Renderer::create(*device, desc);
    REQUIRE(renderer.has_value());

    // The eighteen pipelines of "GBuffer", six without the velocity, six that write it and six that leave it
    // as it is (for the parts that do not move, with the TAA), the six of "Shadow", the five of the ambient
    // occlusion (the first pass, the filter at full and at half resolution, the copy of the depth and the
    // upsampling), the two of "Exposure", the three of "Lighting" (one sample, and the two passes of the
    // MSAA), the four of "Transparent" (each side, with and without the mask for the TAA), the six of
    // "LightmapView", the three of "SMAA", the four of "Tonemap" (for the screen and for the image that
    // "FXAA" and "SMAA" filter, from a 3D image as large as the output at most or larger) and those of
    // "LightClusters", "GBufferView", "FXAA", "DebugDraw" and "TAA" (two, for a 3D image as large as the
    // output or smaller), the nine of FSR 3.1, whose first pass has two, and the two of SGSR 2: none has
    // changed. Those of "GBuffer" with more samples, or with the lightmaps, come with the first frame that
    // uses them.
    kay::rhi::ShaderReloadResult result = device->reloadShaders();
    CHECK(result.checked == 68);
    CHECK(result.reloaded == 0);
    // The shader of "GBufferView" changes into another one with the same entry points: that of "Tonemap".
    std::error_code error;
    std::filesystem::copy_file(scratch.path() / "tonemap.spv", scratch.path() / "gbuffer_view.spv",
                               std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE_FALSE(error);
    result = device->reloadShaders();
    CHECK(result.checked == 68);
    CHECK(result.reloaded == 1);
    CHECK(result.failed == 0);
    checkNoMessages(*device);
}

TEST_CASE("render::Renderer: without its shaders it is not created")
{
    const kay::tests::ScratchDirectory scratch("kay-renderer-tests");
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    kay::render::RendererDesc desc;
    desc.shaderFolder = scratch.path(); // empty
    desc.outputFormat = kOutputFormat;
    {
        const kay::tests::ExpectedErrors expectedErrors; // the files that cannot be read
        CHECK_FALSE(Renderer::create(*device, desc).has_value());
    }
    checkNoMessages(*device);
}
