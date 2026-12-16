// SPDX-License-Identifier: MIT
// The shadow of a spot light (render::ShadowPass and the shadow in render::LightingPass), through
// render::Renderer. A floor, its top at y = 0, a cube one meter wide floating between y = 1 and y = 2 and a
// spot light at y = 4 that looks down: the segment from a point of the floor to the light crosses the cube
// exactly when |x| <= 1 and |z| <= 1, so the shadow is that square. The camera looks at it from the side,
// and sees the floor under the cube too. Without ambient light and with an exposure of 1, a pixel in the
// shadow is black. The tests read hdr back.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "doctest/doctest.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/ShadowPass.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::ExposureMode;
using kay::render::FrameResult;
using kay::render::GBufferView;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::Renderer;
using kay::render::RenderGraph;
using kay::render::RenderLight;
using kay::render::RenderSettings;
using kay::render::RenderView;
using kay::render::ShadowFilter;
using kay::render::ShadowPass;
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
// The exposure value at which the image takes the luminances as they are.
constexpr f32 kNeutralEv100 = -0.26303441f;

// hdr, one linear RGB color a pixel, row by row from the top.
using Hdr = std::vector<std::array<f32, 3>>;

[[nodiscard]] f32 luminance(const std::array<f32, 3>& color)
{
    return 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
}

// One cube one meter wide, white and rough, for both the floor and the floating cube.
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

// The spot light at y = 4, looking down, whose inner cone covers the floor well beyond the shadow.
[[nodiscard]] RenderLight spotFromAbove()
{
    RenderLight light;
    light.type = kay::assets::LightType::Spot;
    light.position = Vec3(0.0f, 4.0f, 0.0f);
    light.direction = Vec3(0.0f, -1.0f, 0.0f);
    light.intensity = 50.0f;
    light.innerConeAngle = kay::math::radians(45.0f);
    light.outerConeAngle = kay::math::radians(50.0f);
    light.castsShadow = true;
    return light;
}

struct ShadowFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    TextureHandle output;
    std::optional<Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    u32 cube = 0;

    ShadowFixture()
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
        settings.exposure.ev100 = kNeutralEv100;
        settings.tonemapper = Tonemapper::None;
        settings.dithering = false;
        // Exact pixels: without the jitter and the blending of the TAA.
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
        view.lights.push_back(spotFromAbove());
    }

    // Draws a frame and reads back the image it shows: hdr, or the view of the G-buffer.
    [[nodiscard]] Hdr draw()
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
        const std::optional<std::vector<std::byte>> bytes =
            device->readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == usize{kSize} * kSize * 4 * sizeof(kay::u16));
        Hdr hdr(usize{kSize} * kSize);
        for (usize pixel = 0; pixel < hdr.size(); ++pixel)
        {
            for (usize channel = 0; channel < 3; ++channel)
            {
                kay::u16 half = 0;
                std::memcpy(&half, bytes->data() + (pixel * 4 + channel) * sizeof(half), sizeof(half));
                hdr[pixel][channel] = kay::math::halfToFloat(half);
            }
        }
        CHECK(device->validationMessageCount() == 0u);
        return hdr;
    }

    // The pixel where the camera sees `point`, by its center.
    [[nodiscard]] std::array<f32, 2> pixelOf(const Vec3& point) const
    {
        const kay::math::Vec4 clip = view.camera.projection * view.camera.view * kay::math::Vec4(point, 1.0f);
        return {(0.5f + 0.5f * clip.x / clip.w) * static_cast<f32>(kSize),
                (0.5f - 0.5f * clip.y / clip.w) * static_cast<f32>(kSize)};
    }

    [[nodiscard]] static f32 at(const Hdr& hdr, std::array<f32, 2> pixel)
    {
        const auto x = static_cast<usize>(std::clamp(pixel[0], 0.0f, static_cast<f32>(kSize - 1)));
        const auto y = static_cast<usize>(std::clamp(pixel[1], 0.0f, static_cast<f32>(kSize - 1)));
        return luminance(hdr[y * kSize + x]);
    }
};

} // namespace

TEST_CASE("render::Shadow: the floor under the cube is in its shadow, as far as the geometry says")
{
    ShadowFixture fixture;
    for (const ShadowFilter filter : kay::render::kShadowFilters)
    {
        CAPTURE(kay::render::toString(filter));
        fixture.settings.shadow.filter = filter;
        const Hdr hdr = fixture.draw();
        REQUIRE(fixture.renderer->shadowClipFromWorld().has_value());
        CHECK(fixture.renderer->shadowDrawCount() == 2u);

        // Under the center of the cube only the ambient light, which is 0; well outside the shadow the light.
        const f32 under = ShadowFixture::at(hdr, fixture.pixelOf(Vec3(0.0f)));
        const f32 outside = ShadowFixture::at(hdr, fixture.pixelOf(Vec3(2.0f, 0.0f, 0.0f)));
        CAPTURE(under);
        CAPTURE(outside);
        CHECK(under < 1e-4f);
        CHECK(outside > 0.1f);

        // Along the row of the floor's line z = 0, the edges of the shadow are where the camera sees x = -1
        // and x = 1, within 2 pixels: the first pixel from the middle that has half of the light beyond.
        const std::array<f32, 2> middle = fixture.pixelOf(Vec3(0.0f));
        const auto row = static_cast<usize>(middle[1]);
        for (const f32 side : {-1.0f, 1.0f})
        {
            CAPTURE(side);
            const f32 expected = fixture.pixelOf(Vec3(side, 0.0f, 0.0f))[0];
            const f32 lit = ShadowFixture::at(hdr, fixture.pixelOf(Vec3(1.5f * side, 0.0f, 0.0f)));
            auto x = static_cast<int>(middle[0]);
            const int step = side < 0.0f ? -1 : 1;
            while (x > 0 && x < static_cast<int>(kSize) - 1 &&
                   luminance(hdr[row * kSize + static_cast<usize>(x)]) < 0.5f * lit)
            {
                x += step;
            }
            // The center of the first lit pixel is at most half a pixel beyond the edge, plus the tolerance.
            const f32 found = static_cast<f32>(x) + 0.5f;
            CAPTURE(expected);
            CAPTURE(found);
            CHECK(std::abs(found - expected) <= 2.0f);
        }
    }
}

TEST_CASE("render::Shadow: no acne on a floor lit at 60 degrees from its normal")
{
    ShadowFixture fixture;
    fixture.view.instances.pop_back(); // only the floor, which nothing shadows
    RenderLight& light = fixture.view.lights.front();
    light.position = Vec3(-2.0f * std::sqrt(3.0f), 2.0f, 0.0f);
    light.direction = glm::normalize(Vec3(0.0f) - light.position);
    light.innerConeAngle = kay::math::radians(25.0f);
    light.outerConeAngle = kay::math::radians(30.0f);
    const Hdr withShadow = fixture.draw();
    REQUIRE(fixture.renderer->shadowClipFromWorld().has_value());
    fixture.settings.setPassEnabled(ShadowPass::kName, false);
    const Hdr without = fixture.draw();
    CHECK_FALSE(fixture.renderer->shadowClipFromWorld().has_value());

    // Every lit pixel has the same light, within 1%.
    u32 lit = 0;
    u32 darker = 0;
    for (usize pixel = 0; pixel < without.size(); ++pixel)
    {
        const f32 reference = luminance(without[pixel]);
        if (reference > 1e-3f)
        {
            ++lit;
            darker += luminance(withShadow[pixel]) < 0.99f * reference ? 1u : 0u;
        }
    }
    CAPTURE(lit);
    CHECK(lit > 1000u);
    CHECK(darker == 0u);
}

TEST_CASE("render::Shadow: turned off, or without a spot light that casts it, nothing is in shadow")
{
    ShadowFixture fixture;
    const Vec3 under(0.0f);

    SUBCASE("the pass turned off")
    {
        fixture.settings.setPassEnabled(ShadowPass::kName, false);
    }
    SUBCASE("no light chosen")
    {
        fixture.view.lights.front().castsShadow = false;
    }
    SUBCASE("a point light, which cannot cast it")
    {
        fixture.view.lights.front().type = kay::assets::LightType::Point;
    }
    const Hdr hdr = fixture.draw();
    CHECK_FALSE(fixture.renderer->shadowClipFromWorld().has_value());
    CHECK(fixture.renderer->shadowDrawCount() == 0u);
    CHECK(ShadowFixture::at(hdr, fixture.pixelOf(under)) > 0.1f);
}

TEST_CASE("render::Shadow: the view Shadow map shows the distances the light sees")
{
    ShadowFixture fixture;
    fixture.settings.gbufferView = GBufferView::ShadowMap;
    fixture.settings.depthViewRange = 10.0f;
    const Hdr shadowMap = fixture.draw();
    // In the middle the light sees the top of the cube, 2 m away: 0.2 of the range, as the screen shows it.
    const std::array<f32, 3> middle = shadowMap[(kSize / 2) * kSize + kSize / 2];
    const f32 expected = std::pow((0.2f + 0.055f) / 1.055f, 2.4f);
    CAPTURE(middle[0]);
    CHECK(std::abs(middle[0] - expected) < 0.01f);

    // Without a light that casts a shadow the view is white.
    fixture.view.lights.front().castsShadow = false;
    const Hdr none = fixture.draw();
    CHECK(none[0][0] == doctest::Approx(1.0f));
}
