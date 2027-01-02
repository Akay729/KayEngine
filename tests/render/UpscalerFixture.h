// SPDX-License-Identifier: MIT
// For the tests of the upscalers (render::Upscaler), through render::Renderer: TaaTests.cpp and
// Fsr3UpscalerTests.cpp. A cube one meter wide, white and rough, lit only by the uniform ambient light, in
// front of the camera: its silhouette is the only edge of the image. The tests read back the image the
// upscaler writes, which is the one the frame shows, before the exposure. The exposure of the screen is low
// (EV100 6), so the weights of the upscalers, which depend on how bright a color is on the screen, are almost
// the same for every color, and their blending stays close to a plain average.
#pragma once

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

namespace kay::tests
{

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

inline constexpr u32 kSize = 128;
inline constexpr Format kOutputFormat = Format::Rgba8Srgb;

// One cube one meter wide, white and rough.
[[nodiscard]] inline kay::assets::SceneAsset cubeAsset()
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

struct UpscalerFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    u32 cube = 0;

    explicit UpscalerFixture(AntiAliasing antiAliasing)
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
        settings.antiAliasing = antiAliasing;
        // The 3D image has the size that the test gives it.
        settings.dynamicResolution.enabled = false;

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
[[nodiscard]] inline f32 meanDifference(const std::vector<f32>& a, const std::vector<f32>& b)
{
    REQUIRE(a.size() == b.size());
    f64 sum = 0.0;
    for (usize i = 0; i < a.size(); ++i)
    {
        sum += static_cast<f64>(std::abs(a[i] - b[i]));
    }
    return static_cast<f32>(sum / static_cast<f64>(a.size()));
}

// The reference for a still scene: the frames at full resolution with the jitter and without a temporal
// antialiasing, averaged. The jitter has kJitterSampleCount positions, so more frames would only repeat them.
// Leaves the settings as they were.
[[nodiscard]] inline std::vector<f32> averageOfJitteredFrames(UpscalerFixture& fixture)
{
    const RenderSettings before = fixture.settings;
    fixture.settings.antiAliasing = AntiAliasing::None;
    fixture.settings.resolutionScale = 1.0f;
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
    fixture.settings = before;
    return reference;
}

} // namespace kay::tests
