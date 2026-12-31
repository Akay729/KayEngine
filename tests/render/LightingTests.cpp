// SPDX-License-Identifier: MIT
// The pass "Lighting" (render::LightingPass) on the GPU. tests/shaders/gbuffer_fill_test.slang fills a 32x32
// G-buffer as if the pass "GBuffer" had drawn a wall facing the camera, 2 m away along its axis: one color,
// normal and material everywhere, at one depth. The pass adds to hdr the light of the test's lights and of
// the ambient light, darkened by the occlusion of the material's map and by an ambient occlusion that the
// test clears to one value; the tests read hdr back and compare every pixel with the C++ reference of
// BrdfReference.h. The reference gets the G-buffer as the GPU stored it, with the albedo as the GPU decodes
// it (tests/shaders/texel_read_test.slang), and the wall's points computed from the camera, not from the
// matrices the shader inverts.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "BrdfReference.h"
#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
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
using kay::i16;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::assets::LightType;
using kay::math::Vec3;
using kay::render::FrameConstantsBuffer;
using kay::render::GBufferTargets;
using kay::render::LightingPass;
using kay::render::RenderCamera;
using kay::render::RenderGraph;
using kay::render::RenderLight;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::PipelineHandle;
using kay::rhi::TextureUsage;
using kay::tests::brdf::DVec3;
namespace brdf = kay::tests::brdf;

constexpr u32 kSize = 32;
constexpr f32 kNearPlane = 0.1f;
constexpr double kWallDistance = 2.0; // meters from the camera, along its axis
// 90 degrees: the wall spans 2 m on each side of the axis.
constexpr f32 kVerticalFov = kay::math::radians(90.0f);
// The light the wall emits: half floats hold these values exactly.
constexpr std::array<f32, 4> kEmissive = {0.125f, 0.25f, 0.375f, 1.0f};

// The camera, looking down and to the left, so that the matrices the shader inverts are not trivial.
const DVec3 kCameraPosition(1.0, 1.5, 2.0);
const DVec3 kForward = glm::normalize(DVec3(-0.3, -0.2, -1.0));
const DVec3 kRight = glm::normalize(glm::cross(kForward, DVec3(0.0, 1.0, 0.0)));
const DVec3 kUp = glm::cross(kRight, kForward);
// The wall faces the camera.
const DVec3 kWallNormal = -kForward;

// Mirror of the push constants of gbuffer_fill_test.slang: 56 bytes, scalar layout.
struct FillConstants
{
    std::array<f32, 4> albedo{};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    f32 depth = 0.0f;
    std::array<f32, 2> material{};
    std::array<f32, 4> hdr{};
};
static_assert(sizeof(FillConstants) == 56 && offsetof(FillConstants, depth) == 28 &&
              offsetof(FillConstants, hdr) == 40);

// Mirror of the push constants of texel_read_test.slang: 20 bytes, and the padding of the u64.
struct TexelReadConstants
{
    u64 values = 0; // Device::bufferAddress of one float4
    u32 texture = 0;
    std::array<u32, 2> texel{};
    u32 padding = 0;
};
static_assert(sizeof(TexelReadConstants) == 24 && offsetof(TexelReadConstants, texel) == 12);

// The wall, as the G-buffer stores it.
struct Wall
{
    std::array<u8, 3> baseColor = {200, 150, 100}; // sRGB bytes of the albedo target
    u8 occlusion = 255;                            // its alpha: the occlusion of the material's map
    u8 roughness = 128;                            // bytes of the material target
    u8 metallic = 0;
    // Reversed Z: kNearPlane / distance. 0 is the far plane: nothing drawn.
    f32 depth = static_cast<f32>(static_cast<double>(kNearPlane) / kWallDistance);
};

// The ambient occlusion the pass gets besides the map's.
struct Occlusion
{
    std::optional<u8> ambient; // the byte of its image, the same everywhere; nullopt: no image
    bool multipleBounces = false;
};

[[nodiscard]] double srgbToLinear(double value)
{
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

[[nodiscard]] double byteValue(u8 value)
{
    return static_cast<double>(value) / 255.0;
}

// The G-buffer as the pass reads it, decoded on the CPU as the GPU decodes it.
struct StoredWall
{
    DVec3 baseColor{0.0};
    double occlusion = 1.0; // the smaller of the map's and of the ambient one
    bool multipleBounces = false;
    DVec3 normal{0.0, 0.0, 1.0};
    double roughness = 0.0;
    double metallic = 0.0;
};

// shaders/common/gbuffer.slang's octahedralDecode.
[[nodiscard]] DVec3 octahedralDecode(double x, double y)
{
    DVec3 normal(x, y, 1.0 - std::abs(x) - std::abs(y));
    if (normal.z < 0.0)
    {
        normal.x = (1.0 - std::abs(y)) * (x >= 0.0 ? 1.0 : -1.0);
        normal.y = (1.0 - std::abs(x)) * (y >= 0.0 ? 1.0 : -1.0);
    }
    return glm::normalize(normal);
}

// The device, the constants of the frame, the pass, the pipelines that fill the G-buffer and read a texel,
// and the buffer of that texel, destroyed in the reverse order.
struct LightingFixture
{
    std::optional<Device> device;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<LightingPass> pass;
    std::optional<kay::render::LightClustersPass> clusters;
    PipelineHandle fill;
    PipelineHandle texelRead;
    kay::rhi::BufferHandle texel;
    RenderCamera camera;

    LightingFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = Device::create(desc);
        REQUIRE(device.has_value());
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        const std::optional<std::vector<std::byte>> lightingShader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "lighting.spv");
        const std::optional<std::vector<std::byte>> lightingVertexShader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "lighting_vertex.spv");
        const std::optional<std::vector<std::byte>> fillShader =
            kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "gbuffer_fill_test.spv");
        const std::optional<std::vector<std::byte>> texelReadShader =
            kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "texel_read_test.spv");
        REQUIRE(lightingShader.has_value());
        REQUIRE(lightingVertexShader.has_value());
        REQUIRE(fillShader.has_value());
        REQUIRE(texelReadShader.has_value());
        kay::render::LightingPassDesc passDesc;
        passDesc.shader = *lightingShader;
        passDesc.vertexShader = *lightingVertexShader;
        pass = LightingPass::create(*device, passDesc);
        REQUIRE(pass.has_value());
        const std::optional<std::vector<std::byte>> clustersShader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "light_clusters.spv");
        REQUIRE(clustersShader.has_value());
        kay::render::LightClustersPassDesc clustersDesc;
        clustersDesc.shader = *clustersShader;
        clusters = kay::render::LightClustersPass::create(*device, clustersDesc);
        REQUIRE(clusters.has_value());
        kay::rhi::GraphicsPipelineDesc fillDesc;
        fillDesc.shader = *fillShader;
        fillDesc.colorFormats = {kay::render::kGBufferAlbedoFormat, kay::render::kGBufferNormalFormat,
                                 kay::render::kGBufferMaterialFormat, kay::render::kGBufferHdrFormat};
        fillDesc.depthFormat = kay::render::kGBufferDepthFormat;
        fillDesc.depthTest = true;
        fillDesc.depthWrite = true;
        fillDesc.depthCompare = kay::rhi::CompareOp::Always;
        fillDesc.cullMode = kay::rhi::CullMode::None;
        fillDesc.debugName = "test: fill the G-buffer";
        fill = device->createGraphicsPipeline(fillDesc);
        REQUIRE(fill.isValid());
        kay::rhi::ComputePipelineDesc texelReadDesc;
        texelReadDesc.shader = *texelReadShader;
        texelReadDesc.debugName = "test: read a texel";
        texelRead = device->createComputePipeline(texelReadDesc);
        REQUIRE(texelRead.isValid());
        kay::rhi::BufferDesc texelDesc;
        texelDesc.size = 4 * sizeof(f32);
        texelDesc.debugName = "test: texel";
        texel = device->createBuffer(texelDesc);
        REQUIRE(texel.isValid());

        const Vec3 position(kCameraPosition);
        camera.position = position;
        camera.view = kay::math::lookAt(position, position + Vec3(kForward), Vec3(0.0f, 1.0f, 0.0f));
        camera.projection = kay::math::perspectiveReverseZ(kVerticalFov, 1.0f, kNearPlane);
        camera.nearPlane = kNearPlane;
    }
    ~LightingFixture()
    {
        if (device)
        {
            device->destroyBuffer(texel);
            device->destroyPipeline(texelRead);
            device->destroyPipeline(fill);
        }
    }
    LightingFixture(const LightingFixture&) = delete;
    LightingFixture& operator=(const LightingFixture&) = delete;
};

// What a run of the pass left: hdr, RGBA, row by row, and the G-buffer it read.
struct LitWall
{
    std::vector<std::array<f32, 4>> hdr;
    StoredWall stored;

    [[nodiscard]] const std::array<f32, 4>& at(u32 x, u32 y) const { return hdr[usize{y} * kSize + x]; }
};

// Fills the G-buffer with `wall`, adds the pass with `lights`, the ambient light and its occlusion, executes
// the graph and reads hdr and the G-buffer back. With `clustered`, the pass gets the lists of the clusters.
[[nodiscard]] LitWall lightWall(LightingFixture& fixture, const Wall& wall,
                                std::span<const RenderLight> lights, f32 ambientLuminance,
                                const Occlusion& occlusion = {}, bool clustered = false)
{
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;
    const GBufferTargets targets =
        kay::render::createGBufferTargets(graph, {kSize, kSize}, TextureUsage::CopySource);
    const u64 frameConstants = fixture.frameConstants->write(fixture.camera, targets.size, 0);

    FillConstants fill;
    for (usize channel = 0; channel < 3; ++channel)
    {
        // The linear value whose sRGB encoding is the byte: the target stores the byte again.
        fill.albedo[channel] = static_cast<f32>(srgbToLinear(byteValue(wall.baseColor[channel])));
    }
    fill.albedo[3] = static_cast<f32>(byteValue(wall.occlusion));
    fill.normal = Vec3(kWallNormal);
    fill.depth = wall.depth;
    fill.material = {static_cast<f32>(byteValue(wall.roughness)), static_cast<f32>(byteValue(wall.metallic))};
    fill.hdr = kEmissive;
    const PipelineHandle fillPipeline = fixture.fill;
    graph.addPass("test: fill the G-buffer")
        .colorAttachment(targets.albedo, kay::rhi::LoadOp::DontCare)
        .colorAttachment(targets.normal, kay::rhi::LoadOp::DontCare)
        .colorAttachment(targets.material, kay::rhi::LoadOp::DontCare)
        .colorAttachment(targets.hdr, kay::rhi::LoadOp::DontCare)
        .depthAttachment(targets.depth, kay::rhi::LoadOp::Clear)
        .execute(
            [fillPipeline, fill](CommandList& commands)
            {
                commands.bindPipeline(fillPipeline);
                commands.pushConstants(fill);
                commands.draw(3);
            });
    // The albedo of the first pixel, as the shaders read it.
    TexelReadConstants texelRead;
    texelRead.values = device.bufferAddress(fixture.texel);
    graph.addPass("test: read the albedo")
        .read(targets.albedo)
        .execute(
            [&device, &graph, albedo = targets.albedo, pipeline = fixture.texelRead,
             texelRead](CommandList& commands) mutable
            {
                texelRead.texture = device.textureIndex(graph.texture(albedo));
                commands.bindPipeline(pipeline);
                commands.pushConstants(texelRead);
                commands.dispatch(1);
            });
    kay::render::LightingParams params;
    params.ambientLuminance = ambientLuminance;
    params.multipleBounces = occlusion.multipleBounces;
    if (occlusion.ambient)
    {
        params.ambientOcclusion = graph.createTexture({kSize, kSize, kay::render::kAmbientOcclusionFormat,
                                                       TextureUsage::None, "test: ambient occlusion"});
        // A pass with no function only clears its attachment.
        graph.addPass("test: ambient occlusion")
            .colorAttachment(params.ambientOcclusion, kay::rhi::LoadOp::Clear,
                             {static_cast<f32>(byteValue(*occlusion.ambient)), 0.0f, 0.0f, 0.0f});
    }
    if (clustered)
    {
        params.clusters = fixture.clusters->addPass(graph, frameConstants, fixture.camera.view,
                                                    fixture.camera.projection, lights, 128);
        REQUIRE(params.clusters.has_value());
    }
    fixture.pass->addPass(graph, targets, frameConstants, lights, params);
    bool executed = false;
    REQUIRE(device.submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
    REQUIRE(executed);

    const auto read = [&](kay::render::GraphTexture texture, usize bytesPerPixel)
    {
        std::optional<std::vector<std::byte>> pixels = device.readTexture(graph.texture(texture), 0);
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == usize{kSize} * kSize * bytesPerPixel);
        return std::move(*pixels);
    };
    LitWall result;
    const std::vector<std::byte> hdr = read(targets.hdr, 8);
    result.hdr.resize(usize{kSize} * kSize);
    for (usize i = 0; i < result.hdr.size(); ++i)
    {
        std::array<u16, 4> halves{};
        std::memcpy(halves.data(), hdr.data() + i * 8, 8);
        for (usize channel = 0; channel < 4; ++channel)
        {
            result.hdr[i][channel] = kay::math::halfToFloat(halves[channel]);
        }
    }
    // The G-buffer holds the same values everywhere: its first pixel.
    std::array<f32, 4> albedo{};
    REQUIRE(device.readBuffer(fixture.texel, 0, std::as_writable_bytes(std::span(albedo))));
    result.stored.baseColor =
        DVec3(static_cast<double>(albedo[0]), static_cast<double>(albedo[1]), static_cast<double>(albedo[2]));
    result.stored.occlusion =
        std::min(static_cast<double>(albedo[3]), byteValue(occlusion.ambient.value_or(255)));
    result.stored.multipleBounces = occlusion.multipleBounces;
    const std::vector<std::byte> normal = read(targets.normal, 4);
    const std::vector<std::byte> material = read(targets.material, 4);
    const auto byteAt = [](const std::vector<std::byte>& bytes, usize i)
    {
        return std::to_integer<u8>(bytes[i]);
    };
    std::array<i16, 2> encoded{};
    std::memcpy(encoded.data(), normal.data(), 4);
    result.stored.normal = octahedralDecode(std::max(static_cast<double>(encoded[0]) / 32767.0, -1.0),
                                            std::max(static_cast<double>(encoded[1]) / 32767.0, -1.0));
    result.stored.roughness = byteValue(byteAt(material, 0));
    result.stored.metallic = byteValue(byteAt(material, 1));
    return result;
}

// The point of the wall that pixel (x, y) shows: its center, on the plane kWallDistance along the camera's
// axis. Row 0 is the top of the image.
[[nodiscard]] DVec3 wallPoint(double x, double y)
{
    const double halfSide = kWallDistance * std::tan(static_cast<double>(kVerticalFov) / 2.0);
    const double ndcX = (x + 0.5) / kSize * 2.0 - 1.0;
    const double ndcY = 1.0 - (y + 0.5) / kSize * 2.0;
    return kCameraPosition + kForward * kWallDistance + kRight * (ndcX * halfSide) + kUp * (ndcY * halfSide);
}

// The reference's hdr at pixel (x, y): the emitted light, the ambient light with its occlusion, and the light
// of the first LightingPass::kMaxLights lights.
[[nodiscard]] DVec3 expectedAt(const StoredWall& stored, u32 x, u32 y, std::span<const RenderLight> lights,
                               double ambientLuminance)
{
    const DVec3 position = wallPoint(x, y);
    const DVec3 toCamera = glm::normalize(kCameraPosition - position);
    const brdf::Material material = brdf::material(stored.baseColor, stored.metallic, stored.roughness);
    DVec3 radiance(static_cast<double>(kEmissive[0]), static_cast<double>(kEmissive[1]),
                   static_cast<double>(kEmissive[2]));
    radiance += brdf::ambientRadiance(material, stored.normal, toCamera, ambientLuminance, stored.occlusion,
                                      stored.multipleBounces);
    const usize count = std::min<usize>(lights.size(), LightingPass::kMaxLights);
    for (usize i = 0; i < count; ++i)
    {
        radiance += brdf::lightRadiance(material, lights[i], position, stored.normal, toCamera);
    }
    return radiance;
}

// Every pixel of hdr matches the reference, within the precision of half floats, and keeps the alpha 1 of
// the emitted light.
void checkWall(const LitWall& lit, std::span<const RenderLight> lights, double ambientLuminance)
{
    u32 wrong = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const DVec3 expected = expectedAt(lit.stored, x, y, lights, ambientLuminance);
            const std::array<f32, 4>& actual = lit.at(x, y);
            bool same = actual[3] == 1.0f;
            for (glm::length_t channel = 0; channel < 3; ++channel)
            {
                const double value = static_cast<double>(actual[static_cast<usize>(channel)]);
                same =
                    same && std::abs(value - expected[channel]) <= 1e-3 * std::abs(expected[channel]) + 5e-4;
            }
            if (!same && wrong++ == 0)
            {
                CAPTURE(x);
                CAPTURE(y);
                CAPTURE(actual[0]);
                CAPTURE(actual[1]);
                CAPTURE(actual[2]);
                CAPTURE(actual[3]);
                CAPTURE(expected.x);
                CAPTURE(expected.y);
                CAPTURE(expected.z);
                CHECK(same); // the first pixel that differs
            }
        }
    }
    CHECK(wrong == 0u);
}

// Every pixel of hdr holds the emitted light alone, exactly: the pass added nothing.
[[nodiscard]] u32 countUnlit(const LitWall& lit)
{
    return static_cast<u32>(std::count(lit.hdr.begin(), lit.hdr.end(), kEmissive));
}

// Every pixel of hdr holds the emitted light plus `added` in every channel.
void checkAdded(const LitWall& lit, f32 added)
{
    u32 wrong = 0;
    for (const std::array<f32, 4>& pixel : lit.hdr)
    {
        for (usize channel = 0; channel < 3; ++channel)
        {
            const f32 expected = kEmissive[channel] + added;
            wrong += std::abs(pixel[channel] - expected) > 1e-3f * expected ? 1u : 0u;
        }
    }
    CHECK(wrong == 0u);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

[[nodiscard]] RenderLight pointLight(const DVec3& position, f32 intensity, f32 range = 0.0f)
{
    RenderLight light;
    light.type = LightType::Point;
    light.position = Vec3(position);
    light.intensity = intensity;
    light.range = range;
    return light;
}

// A directional light that reaches the wall from the upper right of the camera.
[[nodiscard]] RenderLight sunLight(f32 illuminance)
{
    RenderLight light;
    light.type = LightType::Directional;
    light.direction = Vec3(glm::normalize(kForward - 0.4 * kRight - 0.3 * kUp));
    light.color = Vec3(1.0f, 0.9f, 0.8f);
    light.intensity = illuminance;
    return light;
}

} // namespace

TEST_CASE("render::LightingPass: a directional light")
{
    LightingFixture fixture;
    const std::array lights = {sunLight(3.0f)};
    const LitWall lit = lightWall(fixture, Wall{}, lights, 0.0f);
    CHECK(fixture.pass->lightCount() == 1);
    checkWall(lit, lights, 0.0);
    // The wall decoded as it was filled: the reference sees what the pass saw.
    CHECK(lit.stored.roughness == doctest::Approx(128.0 / 255.0));
    CHECK(glm::dot(lit.stored.normal, kWallNormal) == doctest::Approx(1.0));
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: a point light falls off with the square of the distance")
{
    LightingFixture fixture;
    // The light straight in front of the point of pixel (10, 20), at two distances: the light reaches that
    // point from the same direction, and its contribution must drop to a quarter.
    constexpr u32 kX = 10;
    constexpr u32 kY = 20;
    const DVec3 target = wallPoint(kX, kY);
    std::array<std::array<f32, 3>, 2> added{};
    for (usize i = 0; i < 2; ++i)
    {
        const double distance = i == 0 ? 0.5 : 1.0;
        CAPTURE(distance);
        const std::array lights = {pointLight(target + kWallNormal * distance, 1.0f)};
        const LitWall lit = lightWall(fixture, Wall{}, lights, 0.0f);
        checkWall(lit, lights, 0.0);
        for (usize channel = 0; channel < 3; ++channel)
        {
            added[i][channel] = lit.at(kX, kY)[channel] - kEmissive[channel];
        }
    }
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(added[0][channel] / added[1][channel] == doctest::Approx(4.0f).epsilon(3e-3));
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: a light adds nothing beyond its range")
{
    LightingFixture fixture;
    const DVec3 center = wallPoint(16, 16);
    // 1.5 m from the wall with a range of 1 m: no pixel is reached.
    const std::array far = {pointLight(center + kWallNormal * 1.5, 5.0f, 1.0f)};
    CHECK(countUnlit(lightWall(fixture, Wall{}, far, 0.0f)) == kSize * kSize);
    // With a range of 3 m the window of KHR_lights_punctual dims the light toward the edge of the range.
    const std::array near = {pointLight(center + kWallNormal * 1.5, 5.0f, 3.0f)};
    const LitWall lit = lightWall(fixture, Wall{}, near, 0.0f);
    checkWall(lit, near, 0.0);
    CHECK(countUnlit(lit) < kSize * kSize);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: a spot light is whole inside its inner cone and fades out to the outer one")
{
    LightingFixture fixture;
    // 1 m in front of the wall, shining straight at it: the cones of 15 and 35 degrees draw circles of
    // about 0.27 and 0.70 m on the wall, whose pixels are 0.125 m apart.
    const DVec3 position = wallPoint(16, 16) + kWallNormal * 1.0;
    RenderLight spot = pointLight(position, 4.0f);
    spot.type = LightType::Spot;
    spot.direction = Vec3(-kWallNormal);
    spot.innerConeAngle = kay::math::radians(15.0f);
    spot.outerConeAngle = kay::math::radians(35.0f);
    const std::array lights = {spot};
    const LitWall lit = lightWall(fixture, Wall{}, lights, 0.0f);
    checkWall(lit, lights, 0.0);

    // The same light without cones, for the pixels inside the inner one.
    const std::array point = {pointLight(position, 4.0f)};
    u32 inside = 0;
    u32 between = 0;
    u32 outside = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const DVec3 toPoint = glm::normalize(wallPoint(x, y) - position);
            const double angle = std::acos(std::clamp(glm::dot(toPoint, -kWallNormal), -1.0, 1.0));
            const f32 red = lit.at(x, y)[0];
            const double whole = expectedAt(lit.stored, x, y, point, 0.0).x;
            if (angle < static_cast<double>(spot.innerConeAngle) - 1e-3)
            {
                ++inside;
                CHECK(static_cast<double>(red) == doctest::Approx(whole).epsilon(2e-3));
            }
            else if (angle > static_cast<double>(spot.outerConeAngle) + 1e-3)
            {
                ++outside;
                CHECK(red == kEmissive[0]);
            }
            else if (angle > static_cast<double>(spot.innerConeAngle) + 1e-3 &&
                     angle < static_cast<double>(spot.outerConeAngle) - 1e-3)
            {
                ++between;
                CHECK(red > kEmissive[0]);
                CHECK(static_cast<double>(red) < whole);
            }
        }
    }
    CHECK(inside > 0u);
    CHECK(between > 0u);
    CHECK(outside > 0u);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: only the first kMaxLights lights count")
{
    LightingFixture fixture;
    // As many weak lights as the pass takes, then a very bright one that must not show.
    std::vector<RenderLight> lights(LightingPass::kMaxLights, sunLight(1.6f / LightingPass::kMaxLights));
    RenderLight bright = sunLight(100.0f);
    bright.direction = Vec3(glm::normalize(kForward + 0.5 * kRight));
    lights.push_back(bright);
    for (const bool clustered : {false, true})
    {
        CAPTURE(clustered);
        LitWall lit;
        {
            const kay::tests::ExpectedErrors expectedErrors; // the warning about the lights left out
            lit = lightWall(fixture, Wall{}, lights, 0.0f, {}, clustered);
        }
        CHECK(fixture.pass->lightCount() == LightingPass::kMaxLights);
        // The weak lights together light like one of 1.6 lux.
        const std::array one = {sunLight(1.6f)};
        checkWall(lit, one, 0.0);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: with the clusters the light is the same")
{
    LightingFixture fixture;
    std::mt19937 random(20261231); // the same lights at every run
    const auto number = [&random](double min, double max)
    {
        return min + (max - min) * static_cast<double>(random() % 100001) / 100000.0;
    };
    // The wall in the first slice, in the middle ones and in the last.
    for (const double distance : {0.3, 2.0, 11.0, 150.0})
    {
        CAPTURE(distance);
        Wall wall;
        wall.depth = static_cast<f32>(static_cast<double>(kNearPlane) / distance);
        // Around the wall, near and far from it, with ranges that reach a part of it; a few without.
        std::vector<RenderLight> lights(100);
        for (usize i = 0; i < lights.size(); ++i)
        {
            RenderLight& light = lights[i];
            const double depth = distance * number(0.5, 1.1);
            light.position =
                Vec3(kCameraPosition + kForward * depth + kRight * (number(-1.2, 1.2) * distance) +
                     kUp * (number(-1.2, 1.2) * distance));
            light.type = i % 10 == 0  ? LightType::Directional
                         : i % 2 == 0 ? LightType::Spot
                                      : LightType::Point;
            light.direction =
                Vec3(glm::normalize(kForward + kRight * number(-0.8, 0.8) + kUp * number(-0.8, 0.8)));
            light.color = Vec3(static_cast<f32>(number(0.1, 1.0)), static_cast<f32>(number(0.1, 1.0)), 1.0f);
            light.intensity =
                static_cast<f32>((light.type == LightType::Directional ? 0.2 : 2.0) *
                                 (light.type == LightType::Directional ? 1.0 : distance * distance));
            light.range = i % 25 == 3 ? 0.0f : static_cast<f32>(distance * number(0.2, 0.8));
            light.outerConeAngle = static_cast<f32>(number(0.1, 1.5));
            light.innerConeAngle = light.outerConeAngle * 0.7f;
        }
        const LitWall all = lightWall(fixture, wall, lights, 1.0f);
        const LitWall clustered = lightWall(fixture, wall, lights, 1.0f, {}, true);
        u32 different = 0;
        u32 lit = 0;
        for (usize i = 0; i < all.hdr.size(); ++i)
        {
            for (usize channel = 0; channel < 3; ++channel)
            {
                const f32 expected = all.hdr[i][channel];
                different += std::abs(clustered.hdr[i][channel] - expected) > 1e-3f * expected ? 1u : 0u;
                lit += expected > 2.0f * kEmissive[channel] ? 1u : 0u;
            }
        }
        CHECK(different == 0);
        CHECK(lit > all.hdr.size()); // the lights are there
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: the ambient light")
{
    LightingFixture fixture;
    SUBCASE("a white dielectric sends back the ambient luminance")
    {
        // The white furnace, from any direction: 0.8 cd/m².
        Wall wall;
        wall.baseColor = {255, 255, 255};
        const LitWall lit = lightWall(fixture, wall, {}, 0.8f);
        CHECK(fixture.pass->lightCount() == 0);
        checkWall(lit, {}, 0.8);
        checkAdded(lit, 0.8f);
    }
    SUBCASE("a metal reflects it with its color")
    {
        Wall wall;
        wall.metallic = 255;
        const LitWall lit = lightWall(fixture, wall, {}, 0.8f);
        checkWall(lit, {}, 0.8);
        CHECK(countUnlit(lit) == 0u);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: the darker of the two occlusions dims the ambient light")
{
    LightingFixture fixture;
    // A white wall as rough as it can be, whose specular part loses as much light as the diffuse one (the fit
    // of specularOcclusion tends to the occlusion): 0.8 cd/m² times the occlusion, from any direction.
    Wall rough;
    rough.baseColor = {255, 255, 255};
    rough.roughness = 255;
    SUBCASE("the map's alone")
    {
        rough.occlusion = 153; // 0.6
        const LitWall lit = lightWall(fixture, rough, {}, 0.8f);
        checkWall(lit, {}, 0.8);
        checkAdded(lit, 0.8f * 0.6f);
    }
    SUBCASE("the map's, 0.6, with an ambient one of 0.8: not their product")
    {
        rough.occlusion = 153;
        const LitWall lit = lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{204}});
        checkWall(lit, {}, 0.8);
        checkAdded(lit, 0.8f * 0.6f);
    }
    SUBCASE("the ambient one, 0.4, with a map of 0.6")
    {
        rough.occlusion = 153;
        const LitWall lit = lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{102}});
        checkWall(lit, {}, 0.8);
        checkAdded(lit, 0.8f * 0.4f);
    }
    SUBCASE("the reflection of a smooth surface loses less than its diffuse light")
    {
        // A metal has the specular part alone.
        Wall metal;
        metal.metallic = 255;
        metal.roughness = 64;
        const LitWall open = lightWall(fixture, metal, {}, 0.8f);
        const LitWall occluded = lightWall(fixture, metal, {}, 0.8f, Occlusion{u8{153}});
        checkWall(occluded, {}, 0.8);
        const f32 whole = open.at(16, 16)[0] - kEmissive[0];
        const f32 left = occluded.at(16, 16)[0] - kEmissive[0];
        CHECK(left < whole);
        CHECK(left > whole * 0.65f);
    }
    SUBCASE("with the bounces a light surface gets some of it back, a black one nothing")
    {
        rough.baseColor = {255, 255, 255};
        const LitWall white = lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{153}, true});
        checkWall(white, {}, 0.8);
        CHECK(white.at(16, 16)[0] - kEmissive[0] > 0.8f * 0.7f);
        rough.baseColor = {0, 0, 0};
        const LitWall black = lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{153}, true});
        checkWall(black, {}, 0.8);
        CHECK(black.hdr == lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{153}, false}).hdr);
    }
    SUBCASE("an ambient occlusion of 1 changes nothing, not even with the bounces")
    {
        // A surface with both parts: the specular occlusion is 1 too.
        const LitWall without = lightWall(fixture, Wall{}, {}, 0.8f);
        CHECK(lightWall(fixture, Wall{}, {}, 0.8f, Occlusion{u8{255}}).hdr == without.hdr);
        CHECK(lightWall(fixture, Wall{}, {}, 0.8f, Occlusion{u8{255}, true}).hdr == without.hdr);
    }
    SUBCASE("the lights do not see it")
    {
        rough.occlusion = 0;
        const std::array lights = {sunLight(3.0f)};
        const LitWall lit = lightWall(fixture, rough, lights, 0.0f, Occlusion{u8{0}});
        checkWall(lit, lights, 0.0);
        CHECK(countUnlit(lit) == 0u);
        // With both at 0 the ambient light does not arrive at all.
        CHECK(countUnlit(lightWall(fixture, rough, {}, 0.8f, Occlusion{u8{0}})) == kSize * kSize);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: nothing is added where nothing was drawn")
{
    LightingFixture fixture;
    Wall wall;
    wall.depth = 0.0f; // the far plane: the background
    const std::array lights = {sunLight(3.0f)};
    CHECK(countUnlit(lightWall(fixture, wall, lights, 1.0f)) == kSize * kSize);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::LightingPass: the brightest reflections stay within what hdr holds")
{
    LightingFixture fixture;
    // A polished metal and a light of 1000 lux that it reflects into the camera from the point of one pixel:
    // the highlight there is millions of cd/m², beyond the largest half float, 65504.
    constexpr u32 kX = 12;
    constexpr u32 kY = 19;
    Wall mirror;
    mirror.metallic = 255;
    mirror.roughness = 0;
    RenderLight light = sunLight(1000.0f);
    light.direction = Vec3(glm::reflect(glm::normalize(kCameraPosition - wallPoint(kX, kY)), kWallNormal));
    light.color = Vec3(1.0f);
    const std::array lights = {light};
    const LitWall lit = lightWall(fixture, mirror, lights, 20.0f);
    CHECK(expectedAt(lit.stored, kX, kY, lights, 20.0).x > 1e6);
    f32 highest = 0.0f;
    u32 notFinite = 0;
    for (const std::array<f32, 4>& pixel : lit.hdr)
    {
        for (const f32 channel : pixel)
        {
            notFinite += std::isfinite(channel) ? 0u : 1u;
            highest = std::max(highest, channel);
        }
    }
    CHECK(notFinite == 0u);
    CHECK(highest == 32752.0f); // half of the largest, so that the emitted light fits too
    checkNoMessages(*fixture.device);
}
