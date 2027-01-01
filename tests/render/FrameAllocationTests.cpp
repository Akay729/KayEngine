// SPDX-License-Identifier: MIT
// The frame allocates no memory once it has settled: the render graph, the passes and
// the device keep the memory of the frames before. Each kind of frame the Renderer builds runs for 10 frames,
// in which the memory grows to what the frame needs, and then for 100 in which nothing may allocate, from
// Device::beginFrame to Device::endFrame.
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "../rhi/PresentFixture.h"
#include "AllocationCounter.h"
#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/GpuReflections.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "render/TestBlocks.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::DebugDraw;
using kay::render::GBufferView;
using kay::render::RenderSettings;
using kay::render::RenderView;

constexpr u32 kSettlingFrames = 10;
constexpr u32 kCountedFrames = 100;
constexpr f32 kDeltaSeconds = 1.0f / 60.0f;

// A cube in front of a wall, both with the same mesh, and another one of glass beside each of them.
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
    mesh.lightmap.width = 16; // for the view that shows it
    mesh.lightmap.height = 16;
    mesh.lightmap.uvs.resize(mesh.vertices.size());
    asset.materials.emplace_back();
    // The same cube of glass.
    kay::assets::SceneMesh glass = mesh;
    glass.name = "test: glass cube";
    glass.parts[0].material = 1;
    asset.meshes.push_back(std::move(glass));
    kay::assets::Material& transparent = asset.materials.emplace_back();
    transparent.alphaMode = kay::assets::AlphaMode::Blend;
    transparent.baseColorFactor[3] = 0.25f;
    transparent.doubleSided = true;
    return asset;
}

[[nodiscard]] RenderView sceneView(u32 mesh)
{
    RenderView view;
    view.deltaSeconds = kDeltaSeconds;
    view.camera.nearPlane = 0.1f;
    view.instances.push_back(kay::render::RenderInstance{mesh, Mat4(1.0f)});
    view.instances.push_back(kay::render::RenderInstance{
        mesh, glm::scale(glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, -2.0f)), Vec3(8.0f, 8.0f, 0.1f))});
    for (const f32 z : {0.0f, -1.0f})
    {
        view.instances.push_back(
            kay::render::RenderInstance{mesh + 1, glm::translate(Mat4(1.0f), Vec3(1.0f, 0.0f, z))});
    }
    kay::render::RenderLight spot;
    spot.type = kay::assets::LightType::Spot;
    spot.position = Vec3(0.0f, 3.0f, 3.0f);
    spot.direction = glm::normalize(-spot.position);
    spot.intensity = 200.0f;
    spot.castsShadow = true;
    view.lights.push_back(spot);
    kay::render::RenderLight point;
    point.type = kay::assets::LightType::Point;
    point.position = Vec3(1.0f, 1.0f, 1.0f);
    point.intensity = 50.0f;
    view.lights.push_back(point);
    return view;
}

// A page of one black block, for the object 1.
void loadBlackLightmap(kay::render::GpuLightmaps& lightmaps)
{
    kay::assets::Lightmaps description;
    description.pages.push_back({4, 4, kay::Guid{1, 2}, kay::Guid{3, 4}});
    description.places.push_back({1, 0, 0, 0, 4, 4});
    const u32 loading = lightmaps.begin(description);
    for (const auto which : {kay::render::LightmapImage::Light, kay::render::LightmapImage::Direction})
    {
        const auto image = std::make_shared<kay::assets::Image>();
        image->width = 4;
        image->height = 4;
        image->format = which == kay::render::LightmapImage::Light ? kay::assets::PixelFormat::Bc6h
                                                                   : kay::assets::PixelFormat::Bc7;
        image->colorSpace = kay::assets::ColorSpace::Linear;
        image->levels = kay::assets::imageLevels(image->format, 4, 4, 1);
        image->pixels.resize(image->levels[0].size);
        lightmaps.setImage(loading, 0, which, image);
    }
    lightmaps.waitForUploads();
    REQUIRE_FALSE(lightmaps.isEmpty());
}

// A probe over the whole scene.
void loadReflection(kay::render::GpuReflections& reflections)
{
    kay::assets::ReflectionProbes probes;
    kay::assets::ReflectionProbe& probe = probes.probes.emplace_back();
    probe.halfSize = Vec3(10.0f);
    probe.fade = 0.5f;
    probe.luminance = 1.0f;
    probe.side = 128;
    probe.image = kay::Guid{5, 6};
    reflections.setImage(reflections.begin(probes), 0, kay::tests::evenReflection(Vec3(1.0f)));
    reflections.waitForUploads();
    REQUIRE_FALSE(reflections.isEmpty());
}

// The camera and the cube at frame `frame`: both move, so that every frame writes new data.
void moveScene(RenderView& view, u32 frame)
{
    const f32 angle = 0.01f * static_cast<f32>(frame);
    view.camera.previousClipFromWorld = view.camera.projection * view.camera.view;
    view.camera.position = Vec3(3.0f * std::sin(angle), 1.0f, 3.0f * std::cos(angle));
    view.camera.view = glm::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
    view.camera.projection = kay::math::perspectiveReverseZ(
        kay::math::radians(60.0f),
        static_cast<f32>(kay::tests::kWindowWidth) / static_cast<f32>(kay::tests::kWindowHeight), 0.1f);
    view.instances[0].previousWorld = view.instances[0].world;
    view.instances[0].world = glm::rotate(Mat4(1.0f), angle, Vec3(0.0f, 1.0f, 0.0f));
}

} // namespace

TEST_CASE("render::Renderer: a frame that has settled allocates no memory")
{
    // On llvmpipe one frame at the window's resolution takes tens of milliseconds: a quarter of the pixels
    // are enough, the CPU does the same work.
    RenderSettings settings;
    settings.resolutionScale = 0.5f;
    bool debugShapes = false;
    // With more than one, several threads record the draws of "GBuffer" and "Shadow".
    u32 threads = 1;
    bool withLightmaps = false;
    SUBCASE("the default settings, with the TAA") {}
    SUBCASE("the draws recorded by several threads")
    {
        threads = 4;
    }
    SUBCASE("the ambient occlusion at full resolution, and the lines of the debug drawing")
    {
        settings.ambientOcclusion.halfResolution = false;
        debugShapes = true;
    }
    SUBCASE("the MSAA")
    {
        settings.antiAliasing = AntiAliasing::Msaa;
    }
    SUBCASE("no antialiasing and the exposure of the camera")
    {
        settings.antiAliasing = AntiAliasing::None;
        settings.exposure.mode = kay::render::ExposureMode::Camera;
    }
    SUBCASE("a target of the G-buffer")
    {
        settings.gbufferView = GBufferView::Normal;
    }
    SUBCASE("the layout of the lightmaps")
    {
        settings.gbufferView = GBufferView::LightmapUv;
    }
    SUBCASE("the lightmaps, one of which has all the light of a lamp, and the light and the reflections of "
            "the probes")
    {
        withLightmaps = true;
    }

    kay::tests::PresentFixture fixture;
    REQUIRE(fixture.create(false));
    kay::rhi::Device& device = *fixture.device;
    kay::render::GpuAssets assets(device);
    const std::optional<u32> mesh = assets.addAsset(cubeAsset());
    REQUIRE(mesh.has_value());
    kay::render::RendererDesc desc;
    desc.shaderFolder = KAY_SHADER_DIR;
    desc.outputFormat = device.backbufferFormat();
    std::optional<kay::render::Renderer> renderer = kay::render::Renderer::create(device, desc);
    REQUIRE(renderer.has_value());
    renderer->declarePasses(settings);

    kay::JobSystemDesc jobsDesc;
    jobsDesc.threadCount = threads;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    REQUIRE(jobs.has_value());
    const kay::render::GraphRecording recording{&*jobs, /*minDrawsPerPart=*/1};

    RenderView view = sceneView(*mesh);
    kay::render::GpuLightmaps lightmaps(device);
    kay::render::GpuReflections reflections(device);
    if (withLightmaps)
    {
        loadBlackLightmap(lightmaps);
        loadReflection(reflections);
        for (kay::render::RenderInstance& instance : view.instances)
        {
            instance.lightmap = 1;
        }
        view.lights.back().bakeMode = kay::assets::BakeMode::Baked;
        // The cube, which moves.
        view.instances[0].lightmap = 0;
        view.instances[0].ambientLight = 1;
        view.ambientLights.emplace_back().coefficients[0] = Vec3(10.0f);
    }
    DebugDraw debugDraw;
    kay::render::RenderGraph graph;
    kay::render::TexturePool pool(device);
    // Draws a frame, without doctest, which may allocate.
    const auto drawFrame = [&](u32 frame)
    {
        moveScene(view, frame);
        if (debugShapes)
        {
            debugDraw.box({Vec3(-0.5f), Vec3(0.5f)}, kay::render::DebugColor{});
        }
        graph.clear();
        const kay::render::GraphTexture backbuffer =
            graph.importTexture(device.backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
        const std::optional<kay::render::FrameResult> result =
            renderer->addFrame(graph, {backbuffer, device.backbufferSize()}, view, assets, settings,
                               &debugDraw, {&lightmaps, &reflections});
        kay::rhi::CommandList commands = device.commandList();
        return result.has_value() && graph.execute(pool, commands, recording);
    };

    for (u32 frame = 0; frame < kSettlingFrames; ++frame)
    {
        REQUIRE(fixture.beginFrame());
        REQUIRE(drawFrame(frame));
        device.endFrame();
    }
    CHECK(graph.passParts(0) == std::min(threads, 2u)); // "GBuffer" draws the cube and the wall
    u32 drawn = 0;
    kay::tests::AllocationCounter counter(threads > 1 ? kay::tests::AllocationCounter::Threads::Every
                                                      : kay::tests::AllocationCounter::Threads::This);
    for (u32 frame = 0; frame < kCountedFrames; ++frame)
    {
        if (!fixture.beginFrame() || !drawFrame(kSettlingFrames + frame))
        {
            break;
        }
        device.endFrame();
        ++drawn;
    }
    counter.stop();

    CHECK(drawn == kCountedFrames);
    INFO(counter.report());
    CHECK(counter.count() == 0u);
    // What the frames keep is declared.
    CHECK(graph.systemMemoryBytes() > 0u);
    CHECK(renderer->systemMemoryBytes() > 0u);
    CHECK(assets.systemMemoryBytes() > 0u);
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}
