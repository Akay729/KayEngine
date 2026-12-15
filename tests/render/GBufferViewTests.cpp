// SPDX-License-Identifier: MIT
// The view of the G-buffer: the targets are cleared to known values, GBufferViewPass draws each view, and the
// tests read its image back. The image holds linear colors, which an sRGB output encodes: what the screen
// shows is that encoding, which must be the stored value. The depth view takes the near plane from the
// constants of the frame (FrameConstantsBuffer). The shader is shaders/gbuffer_view.slang.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GBufferViewPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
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
using kay::u64;
using kay::usize;
using kay::math::Vec3;
using kay::render::FrameConstantsBuffer;
using kay::render::GBufferTargets;
using kay::render::GBufferView;
using kay::render::GBufferViewParams;
using kay::render::GBufferViewPass;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::LoadOp;
using kay::rhi::TextureUsage;

constexpr u32 kSize = 8;
using Color = std::array<f32, 4>;

// The device, the constants of the frame and the pass, destroyed in the reverse order.
struct ViewFixture
{
    std::optional<Device> device;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<GBufferViewPass> pass;

    ViewFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = Device::create(desc);
        REQUIRE(device.has_value());
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        const std::optional<std::vector<std::byte>> shader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "gbuffer_view.spv");
        REQUIRE(shader.has_value());
        kay::render::GBufferViewPassDesc passDesc;
        passDesc.shader = *shader;
        pass = GBufferViewPass::create(*device, passDesc);
        REQUIRE(pass.has_value());
    }
};

// What the targets are cleared to: a G-buffer where the same surface covers every pixel.
struct TargetValues
{
    Color albedo = {0.25f, 0.5f, 0.75f, 0.6f};  // linear; the map's occlusion in alpha
    std::array<f32, 2> normal = {0.0f, 0.0f};   // octahedral
    Color material = {0.3f, 0.7f, 0.0f, 0.0f};  // roughness, metallic
    f32 depth = 0.25f;                          // 0: nothing drawn
    std::optional<f32> ambientOcclusion = 0.8f; // nullopt: the frame does not compute it
};

// The view's image, every pixel, in linear RGBA. The camera that "drew" the targets has its near plane at
// 0.1 m.
[[nodiscard]] std::vector<Color> drawView(ViewFixture& fixture, const TargetValues& values,
                                          GBufferViewParams params)
{
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;
    const GBufferTargets targets = kay::render::createGBufferTargets(graph, {kSize, kSize});
    kay::render::RenderCamera camera;
    camera.nearPlane = 0.1f;
    const u64 frameConstants = fixture.frameConstants->write(camera, targets.size, 0);
    // A pass with no function only clears its attachments. hdr is not used: it gets no texture.
    graph.addPass("Fill")
        .colorAttachment(targets.albedo, LoadOp::Clear, values.albedo)
        .colorAttachment(targets.normal, LoadOp::Clear, {values.normal[0], values.normal[1], 0.0f, 0.0f})
        .colorAttachment(targets.material, LoadOp::Clear, values.material)
        .depthAttachment(targets.depth, LoadOp::Clear, values.depth);
    if (values.ambientOcclusion)
    {
        params.ambientOcclusion = graph.createTexture(
            {kSize, kSize, kay::render::kAmbientOcclusionFormat, {}, "test: ambient occlusion"});
        graph.addPass("Fill the ambient occlusion")
            .colorAttachment(params.ambientOcclusion, LoadOp::Clear,
                             {*values.ambientOcclusion, 0.0f, 0.0f, 0.0f});
    }
    params.extraUsage = TextureUsage::CopySource;
    const GraphTexture image = fixture.pass->addPass(graph, targets, frameConstants, params);
    bool executed = false;
    REQUIRE(device.submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
    REQUIRE(executed);

    const std::optional<std::vector<std::byte>> bytes = device.readTexture(graph.texture(image), 0);
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() == usize{kSize} * kSize * 8); // the targets' size, four halves per pixel
    std::vector<Color> pixels(usize{kSize} * kSize);
    for (usize pixel = 0; pixel < pixels.size(); ++pixel)
    {
        std::array<u16, 4> halves{};
        std::memcpy(halves.data(), bytes->data() + pixel * 8, 8);
        for (usize channel = 0; channel < 4; ++channel)
        {
            pixels[pixel][channel] = kay::math::halfToFloat(halves[channel]);
        }
    }
    return pixels;
}

// The view's image, which must be the same everywhere: the targets are uniform.
[[nodiscard]] Color viewColor(ViewFixture& fixture, const TargetValues& values, GBufferView view,
                              f32 depthRange = 1.0f)
{
    GBufferViewParams params;
    params.view = view;
    params.depthRange = depthRange;
    const std::vector<Color> pixels = drawView(fixture, values, params);
    for (const Color& pixel : pixels)
    {
        CHECK(pixel == pixels.front());
    }
    CHECK(pixels.front()[3] == 1.0f);
    return pixels.front();
}

// What the screen shows of a linear value: the sRGB encoding (IEC 61966-2-1).
[[nodiscard]] f32 onScreen(f32 linear)
{
    return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
}

// The screen shows `expected` in red, green and blue, within the targets' rounding.
void checkShown(const Color& color, const Vec3& expected, f32 tolerance = 0.004f)
{
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(std::abs(onScreen(color[channel]) - expected[static_cast<Vec3::length_type>(channel)]) <=
              tolerance);
    }
}

// shaders/common/gbuffer.slang's octahedralEncode.
[[nodiscard]] std::array<f32, 2> octahedralEncode(const Vec3& normal)
{
    const Vec3 folded = normal / (std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z));
    if (folded.z >= 0.0f)
    {
        return {folded.x, folded.y};
    }
    return {(1.0f - std::abs(folded.y)) * (folded.x >= 0.0f ? 1.0f : -1.0f),
            (1.0f - std::abs(folded.x)) * (folded.y >= 0.0f ? 1.0f : -1.0f)};
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
}

} // namespace

TEST_CASE("render::GBufferViewPass: each view shows its target as stored")
{
    ViewFixture fixture;
    TargetValues values;
    // A normal turned away from +Z, so that the octahedron folds it.
    const Vec3 normal = glm::normalize(Vec3(0.2f, -0.4f, -0.6f));
    values.normal = octahedralEncode(normal);

    // The albedo comes out linear: the screen shows the colors the sRGB target stores.
    const Color albedo = viewColor(fixture, values, GBufferView::Albedo);
    CHECK(albedo[0] == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(albedo[1] == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(albedo[2] == doctest::Approx(0.75f).epsilon(0.01));
    // The values come out decoded, so that the screen shows them as they are: 8 bits each.
    checkShown(viewColor(fixture, values, GBufferView::MapOcclusion), Vec3(0.6f));
    checkShown(viewColor(fixture, values, GBufferView::AmbientOcclusion), Vec3(0.8f));
    checkShown(viewColor(fixture, values, GBufferView::Roughness), Vec3(0.3f));
    checkShown(viewColor(fixture, values, GBufferView::Metallic), Vec3(0.7f));
    checkShown(viewColor(fixture, values, GBufferView::Normal), normal * 0.5f + 0.5f);
    // Depth 0.25 with the near plane at 0.1 m: 0.4 m away, gray over a range of 1 m, white over 0.2 m.
    checkShown(viewColor(fixture, values, GBufferView::Depth, 1.0f), Vec3(0.4f), 0.001f);
    checkShown(viewColor(fixture, values, GBufferView::Depth, 2.0f), Vec3(0.2f), 0.001f);
    checkShown(viewColor(fixture, values, GBufferView::Depth, 0.2f), Vec3(1.0f), 0.001f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferViewPass: where nothing was drawn the views are black and the depth white")
{
    ViewFixture fixture;
    TargetValues values;
    values.depth = 0.0f; // the far plane, at infinity
    for (const GBufferView view :
         {GBufferView::Albedo, GBufferView::MapOcclusion, GBufferView::AmbientOcclusion, GBufferView::Normal,
          GBufferView::Roughness, GBufferView::Metallic})
    {
        const std::string name(kay::render::toString(view));
        CAPTURE(name);
        checkShown(viewColor(fixture, values, view), Vec3(0.0f), 0.0f);
    }
    checkShown(viewColor(fixture, values, GBufferView::Depth), Vec3(1.0f), 0.001f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferViewPass: without the ambient occlusion its view is white")
{
    ViewFixture fixture;
    TargetValues values;
    values.ambientOcclusion = std::nullopt;
    checkShown(viewColor(fixture, values, GBufferView::AmbientOcclusion), Vec3(1.0f), 0.001f);
    checkNoMessages(*fixture.device);
}
