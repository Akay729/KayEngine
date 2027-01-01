// SPDX-License-Identifier: MIT
// Renderer::pick: what is under a point of the image, on a few cubes in front of the camera.
#include <array>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/PickingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::math::Mat4;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::platform::Extent2D;
using kay::render::AntiAliasing;
using kay::render::PickResult;

constexpr u32 kWidth = 160;
constexpr u32 kHeight = 90;
constexpr kay::rhi::Format kOutputFormat = kay::rhi::Format::Rgba8Srgb;
constexpr Vec3 kEye{0.0f, 1.0f, 6.0f};

// Three cubes of a meter: an opaque one, one of glass and one that an alpha of 0 makes invisible.
[[nodiscard]] kay::assets::SceneAsset cubes()
{
    kay::assets::SceneAsset asset;
    for (const f32 alpha : {1.0f, 0.1f, 0.0f})
    {
        kay::assets::Material& material = asset.materials.emplace_back();
        material.baseColorFactor[3] = alpha;
        material.alphaMode = alpha < 1.0f ? kay::assets::AlphaMode::Blend : kay::assets::AlphaMode::Opaque;
        kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
        mesh.name = "cube";
        const kay::assets::Mesh cube = kay::assets::makeCube(1.0f);
        mesh.vertices = cube.vertices;
        mesh.indices.assign(cube.indices.begin(), cube.indices.end());
        kay::assets::MeshPart& part = mesh.parts.emplace_back();
        part.indexCount = static_cast<u32>(mesh.indices.size());
        part.material = static_cast<u32>(asset.materials.size() - 1);
        kay::assets::computeBounds(mesh);
    }
    return asset;
}

struct PickingFixture
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::render::GpuAssets> assets;
    kay::rhi::TextureHandle output;
    std::optional<kay::render::Renderer> renderer;
    std::optional<kay::render::TexturePool> pool;
    kay::render::RenderGraph graph;
    kay::render::RenderView view;
    kay::render::RenderSettings settings;
    u32 cube = 0;

    PickingFixture()
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(deviceDesc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        const std::optional<u32> first = assets->addAsset(cubes());
        REQUIRE(first.has_value());
        cube = *first;
        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kWidth;
        outputDesc.height = kHeight;
        outputDesc.format = kOutputFormat;
        outputDesc.usage = kay::rhi::TextureUsage::ColorAttachment;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = kOutputFormat;
        desc.picking = true;
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        pool.emplace(*device);
        kay::render::Renderer::declarePasses(settings);

        view.camera.position = kEye;
        view.camera.view = kay::math::lookAt(kEye, Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.projection = kay::math::perspectiveReverseZ(
            kay::math::radians(50.0f), static_cast<f32>(kWidth) / static_cast<f32>(kHeight), 0.1f);
    }

    void add(u32 mesh, const Vec3& position, u32 id)
    {
        kay::render::RenderInstance& instance =
            view.instances.emplace_back(cube + mesh, glm::translate(Mat4(1.0f), position));
        instance.id = id;
    }

    // Where a point of the world is in the image, in pixels.
    [[nodiscard]] Vec2 pixelOf(const Vec3& point) const
    {
        const kay::math::Vec4 clip = view.camera.projection * view.camera.view * kay::math::Vec4(point, 1.0f);
        return {(clip.x / clip.w * 0.5f + 0.5f) * static_cast<f32>(kWidth),
                (0.5f - clip.y / clip.w * 0.5f) * static_cast<f32>(kHeight)};
    }

    // Draws a frame and returns how many passes it has.
    u32 draw()
    {
        graph.clear();
        const kay::render::GraphTexture target =
            graph.importTexture(output, kay::rhi::TextureState::ColorAttachment, "Output");
        REQUIRE(renderer->addFrame(graph, {target, Extent2D{kWidth, kHeight}}, view, *assets, settings)
                    .has_value());
        bool executed = false;
        REQUIRE(device->submitImmediate([&](kay::rhi::CommandList& commands)
                                        { executed = graph.execute(*pool, commands); }));
        REQUIRE(executed);
        return graph.passCount();
    }

    [[nodiscard]] PickResult pick(const Vec2& position)
    {
        renderer->pick(position);
        for (u32 frame = 0; frame < kay::rhi::kFramesInFlight; ++frame)
        {
            draw();
            CHECK_FALSE(renderer->takePick().has_value());
        }
        draw();
        const std::optional<PickResult> result = renderer->takePick();
        REQUIRE(result.has_value());
        CHECK_FALSE(renderer->takePick().has_value());
        return *result;
    }
};

} // namespace

TEST_CASE("render::Renderer: pick finds the instance at the center of each object")
{
    PickingFixture fixture;
    const std::array<Vec3, 3> places{Vec3(-2.0f, 1.0f, 0.0f), Vec3(0.0f, 0.5f, -1.0f),
                                     Vec3(2.0f, 2.0f, 0.0f)};
    const std::array<u32, 3> ids{0, 7, kay::render::PickingPass::kMaxId};
    for (u32 i = 0; i < places.size(); ++i)
    {
        fixture.add(0, places[i], ids[i]);
    }
    for (const AntiAliasing antiAliasing : {AntiAliasing::Taa, AntiAliasing::Msaa, AntiAliasing::None})
    {
        CAPTURE(kay::render::toString(antiAliasing));
        fixture.settings.antiAliasing = antiAliasing;
        // The answer does not depend on the resolution of the 3D image either.
        fixture.settings.resolutionScale = antiAliasing == AntiAliasing::None ? 0.5f : 1.0f;
        for (u32 i = 0; i < places.size(); ++i)
        {
            CAPTURE(i);
            // The face towards the camera is half a meter before the center.
            const Vec3 face = places[i] + Vec3(0.0f, 0.0f, 0.5f);
            const PickResult result = fixture.pick(fixture.pixelOf(face));
            REQUIRE(result.id.has_value());
            CHECK(*result.id == ids[i]);
            CHECK(glm::distance(result.position, face) < 0.01f);
        }
    }
    // Between two of them there is nothing.
    CHECK_FALSE(fixture.pick(fixture.pixelOf({-1.0f, 2.5f, 0.0f})).id.has_value());
    CHECK_FALSE(fixture.pick({0.5f, 0.5f}).id.has_value());
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: pick finds the glass and what is nearest, not what cannot be seen")
{
    PickingFixture fixture;
    fixture.add(0, {0.0f, 1.0f, -2.0f}, 1);
    fixture.add(1, {0.0f, 1.0f, 0.0f}, 2);
    fixture.add(2, {0.0f, 1.0f, 2.0f}, 3);
    const Vec2 center{0.5f * static_cast<f32>(kWidth), 0.5f * static_cast<f32>(kHeight)};
    PickResult result = fixture.pick(center);
    REQUIRE(result.id.has_value());
    CHECK(*result.id == 2);
    CHECK(result.position.z == doctest::Approx(0.5f));
    fixture.view.instances.erase(fixture.view.instances.begin() + 1);
    result = fixture.pick(center);
    REQUIRE(result.id.has_value());
    CHECK(*result.id == 1);
}

TEST_CASE("render::Renderer: the passes of pick are in the frame that asks and in no other")
{
    PickingFixture fixture;
    fixture.add(0, {0.0f, 1.0f, 0.0f}, 4);
    const u32 before = fixture.draw();
    fixture.renderer->pick({80.0f, 45.0f});
    CHECK(fixture.draw() == before + 2);
    CHECK(fixture.graph.passName(1) == kay::render::PickingPass::kName);
    CHECK(fixture.draw() == before);
}

TEST_CASE("render::pixelProjection: the center of the pixel is the middle of the image")
{
    const Mat4 narrow = kay::render::pixelProjection(Mat4(1.0f), {10.5f, 20.5f}, {100, 50});
    const auto at = [&narrow](f32 x, f32 y)
    {
        // The pixel in normalized device coordinates, with Y up.
        return Vec2(narrow * kay::math::Vec4(2.0f * x / 100.0f - 1.0f, 1.0f - 2.0f * y / 50.0f, 0.5f, 1.0f));
    };
    CHECK(glm::distance(at(10.5f, 20.5f), Vec2(0.0f)) < 1e-4f);
    CHECK(glm::distance(at(10.0f, 20.0f), Vec2(-1.0f, 1.0f)) < 1e-4f);
    CHECK(glm::distance(at(11.0f, 21.0f), Vec2(1.0f, -1.0f)) < 1e-4f);
}
