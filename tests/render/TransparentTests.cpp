// SPDX-License-Identifier: MIT
// The pass "Transparent" (render::TransparentPass) in the frames of render::Renderer: squares two meters wide
// that face the camera, in front of an opaque wall. The tests read hdr back and compare it with the formula
// of the blending, with the light of the surfaces computed by the C++ reference of BrdfReference.h.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "BrdfReference.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/render/TransparentPass.h"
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
using kay::assets::AlphaMode;
using kay::assets::LightType;
using kay::assets::Material;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::RenderGraph;
using kay::render::RenderInstance;
using kay::render::RenderLight;
using kay::render::RenderSettings;
using kay::render::RenderView;
using kay::render::TransparentPass;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::TextureState;
using kay::rhi::TextureUsage;
using kay::tests::brdf::DVec3;
namespace brdf = kay::tests::brdf;

constexpr u32 kSize = 128;
constexpr kay::rhi::Format kOutputFormat = kay::rhi::Format::Rgba8Srgb;
constexpr f32 kCameraDistance = 3.0f; // from the origin, along +Z

using Color = std::array<f32, 3>;

// hdr, row by row from the top.
struct Hdr
{
    std::vector<Color> pixels;

    [[nodiscard]] const Color& at(u32 x, u32 y) const { return pixels[usize{y} * kSize + x]; }
    [[nodiscard]] const Color& middle() const { return at(kSize / 2, kSize / 2); }
};

// A material that reflects nothing but the 4% of every dielectric, and emits `emitted`.
[[nodiscard]] Material emitting(const Color& emitted, std::optional<f32> alpha = std::nullopt)
{
    Material material;
    material.baseColorFactor = {0.0f, 0.0f, 0.0f, alpha.value_or(1.0f)};
    material.metallicFactor = 0.0f;
    material.emissiveFactor = emitted;
    material.alphaMode = alpha ? AlphaMode::Blend : AlphaMode::Opaque;
    return material;
}

// A mesh for each material, with the number of the material: a square two meters wide that faces +Z.
[[nodiscard]] kay::assets::SceneAsset squares(std::vector<Material> materials,
                                              std::vector<kay::assets::SceneImage> images)
{
    kay::assets::SceneAsset asset;
    asset.images = std::move(images);
    for (u32 material = 0; material < materials.size(); ++material)
    {
        kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
        mesh.name = "test: square";
        for (const std::array<f32, 2>& corner :
             {std::array<f32, 2>{-1.0f, -1.0f}, std::array<f32, 2>{1.0f, -1.0f},
              std::array<f32, 2>{1.0f, 1.0f}, std::array<f32, 2>{-1.0f, 1.0f}})
        {
            kay::assets::MeshVertex vertex{};
            vertex.position = {corner[0], corner[1], 0.0f};
            vertex.normal = {0.0f, 0.0f, 1.0f};
            vertex.uv = {0.5f + 0.5f * corner[0], 0.5f - 0.5f * corner[1]};
            mesh.vertices.push_back(vertex);
        }
        mesh.indices = {0, 1, 2, 0, 2, 3};
        kay::assets::MeshPart part;
        part.indexCount = 6;
        part.material = material;
        mesh.parts.push_back(part);
        kay::assets::computeBounds(mesh);
    }
    asset.materials = std::move(materials);
    return asset;
}

struct TransparentFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    kay::rhi::TextureHandle output;
    std::optional<kay::render::Renderer> renderer;
    RenderView view;
    RenderSettings settings;
    std::vector<std::string> passes; // of the last frame

    explicit TransparentFixture(std::vector<Material> materials,
                                std::vector<kay::assets::SceneImage> images = {})
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = Device::create(deviceDesc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        REQUIRE(assets->addAsset(squares(std::move(materials), std::move(images))) == 0u);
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
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        renderer->declarePasses(settings);
        settings.ambientLuminance = 0.0f;
        settings.exposure.mode = kay::render::ExposureMode::Manual;
        settings.exposure.ev100 = 0.0f;
        // Exact pixels: without the jitter and the blending of the TAA.
        settings.antiAliasing = AntiAliasing::None;
        settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);

        view.camera.position = Vec3(0.0f, 0.0f, kCameraDistance);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.nearPlane = 0.1f;
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
    }

    // Adds the square of `material`, with its center on the axis of the camera at `z` or at `center`.
    void add(u32 material, f32 z, f32 scale = 1.0f) { add(material, Vec3(0.0f, 0.0f, z), scale); }
    void add(u32 material, const Vec3& center, f32 scale = 1.0f)
    {
        view.instances.emplace_back(material,
                                    glm::scale(glm::translate(Mat4(1.0f), center), Vec3(scale, scale, 1.0f)));
    }

    // Draws a frame and reads back the image it shows, hdr.
    [[nodiscard]] Hdr draw()
    {
        kay::render::TexturePool pool(*device);
        RenderGraph graph;
        const GraphTexture target =
            graph.importTexture(output, TextureState::ColorAttachment, "test: output");
        const std::optional<kay::render::FrameResult> frame =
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
        passes.clear();
        for (u32 pass = 0; pass < graph.passCount(); ++pass)
        {
            passes.emplace_back(graph.passName(pass));
        }
        const std::optional<std::vector<std::byte>> bytes =
            device->readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == usize{kSize} * kSize * 4 * sizeof(kay::u16));
        Hdr hdr;
        hdr.pixels.resize(usize{kSize} * kSize);
        for (usize pixel = 0; pixel < hdr.pixels.size(); ++pixel)
        {
            for (usize channel = 0; channel < 3; ++channel)
            {
                kay::u16 half = 0;
                std::memcpy(&half, bytes->data() + (pixel * 4 + channel) * sizeof(half), sizeof(half));
                hdr.pixels[pixel][channel] = kay::math::halfToFloat(half);
            }
        }
        CHECK(device->validationMessageCount() == 0u);
        CHECK(device->loaderMessageCount() == 0u);
        return hdr;
    }

    [[nodiscard]] bool hasPass(std::string_view name) const
    {
        return std::ranges::find(passes, name) != passes.end();
    }

    // The point of the plane at `z` that pixel (x, y) sees through its center.
    [[nodiscard]] static DVec3 pointAt(u32 x, u32 y, double z)
    {
        const double halfHeight = std::tan(glm::radians(30.0)) * (double{kCameraDistance} - z);
        return {((x + 0.5) / kSize * 2.0 - 1.0) * halfHeight, (1.0 - (y + 0.5) / kSize * 2.0) * halfHeight,
                z};
    }
};

// `above`, of opacity `alpha`, over `below`.
[[nodiscard]] Color over(const Color& above, f32 alpha, const Color& below)
{
    Color result{};
    for (usize channel = 0; channel < 3; ++channel)
    {
        result[channel] = above[channel] * alpha + below[channel] * (1.0f - alpha);
    }
    return result;
}

void checkColor(const Color& actual, const Color& expected, double epsilon = 0.004)
{
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(actual[channel] == doctest::Approx(expected[channel]).epsilon(epsilon).scale(0.05));
    }
}

[[nodiscard]] Color colorOf(const DVec3& color)
{
    return {static_cast<f32>(color.x), static_cast<f32>(color.y), static_cast<f32>(color.z)};
}

constexpr Color kWall = {0.5f, 0.25f, 1.0f};
constexpr Color kRed = {0.75f, 0.125f, 0.0f};
constexpr Color kGreen = {0.0f, 0.5f, 0.25f};

} // namespace

TEST_CASE("render::Transparent: a surface is lit as the reference says and blended over what is behind")
{
    Material glass;
    glass.baseColorFactor = {0.5f, 0.7f, 0.9f, 0.4f};
    glass.metallicFactor = 0.0f;
    glass.roughnessFactor = 0.5f;
    glass.emissiveFactor = {0.125f, 0.0f, 0.25f};
    glass.alphaMode = AlphaMode::Blend;
    TransparentFixture fixture({emitting(kWall), glass});
    fixture.settings.ambientLuminance = 0.5f;
    RenderLight point;
    point.type = LightType::Point;
    point.position = Vec3(0.5f, 0.8f, 1.5f);
    point.intensity = 20.0f;
    point.range = 10.0f;
    RenderLight sun;
    sun.type = LightType::Directional;
    sun.direction = glm::normalize(Vec3(0.3f, -0.5f, -1.0f));
    sun.color = Vec3(1.0f, 0.8f, 0.6f);
    sun.intensity = 3.0f;
    fixture.view.lights = {point, sun};
    SUBCASE("with the lists of the clusters") {}
    SUBCASE("without")
    {
        fixture.settings.setPassEnabled("LightClusters", false);
    }

    fixture.add(0, -1.0f, 4.0f);
    const Hdr behind = fixture.draw();
    CHECK_FALSE(fixture.hasPass(TransparentPass::kName)); // nothing for it to draw
    CHECK(fixture.renderer->transparentDrawCount() == 0);
    fixture.add(1, 0.0f, 0.5f);
    const Hdr image = fixture.draw();
    CHECK(fixture.hasPass(TransparentPass::kName));
    CHECK(fixture.renderer->transparentDrawCount() == 1);
    CHECK(fixture.renderer->drawCount() == 1); // the pass "GBuffer" leaves it out
    CHECK(fixture.renderer->triangleCount() == 4);

    const brdf::Material material = brdf::material(DVec3(0.5, 0.7, 0.9), 0.0, 0.5);
    const DVec3 normal(0.0, 0.0, 1.0);
    // The square goes from -0.5 to 0.5 m: about a third of the image, which sees 3.46 m of its plane.
    for (const std::array<u32, 2>& pixel :
         {std::array<u32, 2>{64, 64}, std::array<u32, 2>{50, 52}, std::array<u32, 2>{77, 75}})
    {
        CAPTURE(pixel[0]);
        CAPTURE(pixel[1]);
        const DVec3 position = TransparentFixture::pointAt(pixel[0], pixel[1], 0.0);
        const DVec3 toCamera = glm::normalize(DVec3(0.0, 0.0, double{kCameraDistance}) - position);
        const DVec3 light = brdf::lightRadiance(material, point, position, normal, toCamera) +
                            brdf::lightRadiance(material, sun, position, normal, toCamera) +
                            brdf::ambientRadiance(material, normal, toCamera, 0.5) + DVec3(0.125, 0.0, 0.25);
        const Color& below = behind.at(pixel[0], pixel[1]);
        checkColor(image.at(pixel[0], pixel[1]), over(colorOf(light), 0.4f, below));
    }
    // Beside it nothing changes.
    CHECK(image.at(20, 64) == behind.at(20, 64));

    // Without the lights it emits its own, as the opaque surfaces.
    fixture.settings.setPassEnabled(kay::render::LightingPass::kName, false);
    checkColor(fixture.draw().middle(), over({0.125f, 0.0f, 0.25f}, 0.4f, kWall));
    // And turned off it is not there.
    fixture.settings.setPassEnabled(TransparentPass::kName, false);
    checkColor(fixture.draw().middle(), kWall);
    CHECK_FALSE(fixture.hasPass(TransparentPass::kName));
    CHECK(fixture.renderer->transparentDrawCount() == 0);
}

TEST_CASE("render::Transparent: from the farthest to the nearest, whatever the order of the view")
{
    TransparentFixture fixture({emitting(kWall), emitting(kRed, 0.5f), emitting(kGreen, 0.25f)});
    fixture.add(0, -1.0f, 4.0f);
    fixture.add(1, -0.5f); // red behind
    fixture.add(2, 0.5f, 0.5f);
    const Hdr image = fixture.draw();
    CHECK(fixture.renderer->transparentDrawCount() == 2);
    checkColor(image.middle(), over(kGreen, 0.25f, over(kRed, 0.5f, kWall)));

    std::swap(fixture.view.instances[1], fixture.view.instances[2]);
    CHECK(fixture.draw().pixels == image.pixels);

    // Seen from the other side of the green one, the red one is still the farthest: the distance counts, not
    // where the camera looks. With the green one behind the red one the color changes.
    fixture.view.instances.resize(1);
    fixture.add(2, -0.5f);
    fixture.add(1, 0.5f, 0.5f);
    checkColor(fixture.draw().middle(), over(kRed, 0.5f, over(kGreen, 0.25f, kWall)));
}

TEST_CASE("render::Transparent: an opaque surface hides what is behind it, and not what is in front")
{
    TransparentFixture fixture({emitting(kWall), emitting(kRed, 0.5f)});
    fixture.add(0, 0.0f, 0.5f);
    const Hdr wall = fixture.draw();
    fixture.add(1, -0.5f); // larger than the wall: seen around it
    const Hdr behind = fixture.draw();
    CHECK(behind.middle() == wall.middle());
    checkColor(behind.at(89, 64), over(kRed, 0.5f, {0.0f, 0.0f, 0.0f}));
    fixture.view.instances.pop_back();
    fixture.add(1, 0.5f);
    checkColor(fixture.draw().middle(), over(kRed, 0.5f, kWall));

    // Nothing transparent in the view: the pass does not run, although the scene has some.
    fixture.view.instances.pop_back();
    fixture.add(1, Vec3(50.0f, 0.0f, 0.0f));
    CHECK(fixture.draw().pixels == wall.pixels);
    CHECK_FALSE(fixture.hasPass(TransparentPass::kName));
}

TEST_CASE("render::Transparent: a double-sided mesh shows its back faces through the front ones")
{
    // A closed box of one material, with a light inside: the front face, whose normal goes toward the camera,
    // gets nothing from it, and the back face, whose normal turns toward the camera, is lit.
    Material material;
    material.baseColorFactor = {0.8f, 0.6f, 0.4f, 0.5f};
    material.metallicFactor = 0.0f;
    material.roughnessFactor = 1.0f;
    material.alphaMode = AlphaMode::Blend;
    material.doubleSided = true;
    TransparentFixture fixture({material});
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
    asset.materials.push_back(material);
    const std::optional<u32> box = fixture.assets->addAsset(asset);
    REQUIRE(box.has_value());
    RenderLight light;
    light.type = LightType::Point;
    light.intensity = 2.0f;
    fixture.view.lights.push_back(light);

    // The back face alone, as a square in its place.
    fixture.add(0, -0.5f);
    const Color back = fixture.draw().middle();
    CHECK(back[0] > 0.05f);
    CHECK(fixture.renderer->transparentDrawCount() == 2);
    const Color expected = over({0.0f, 0.0f, 0.0f}, 0.5f, back);

    fixture.view.instances.clear();
    fixture.view.instances.emplace_back(*box, Mat4(1.0f));
    checkColor(fixture.draw().middle(), expected);
    // Mirrored, its front faces are clockwise: the same image.
    fixture.view.instances[0].world = glm::scale(Mat4(1.0f), Vec3(-1.0f, 1.0f, 1.0f));
    checkColor(fixture.draw().middle(), expected);
}

TEST_CASE("render::Transparent: in the shadow of an opaque surface the spot light does not reach it")
{
    Material glass;
    glass.baseColorFactor = {0.8f, 0.8f, 0.8f, 0.4f};
    glass.metallicFactor = 0.0f;
    glass.alphaMode = AlphaMode::Blend;
    TransparentFixture fixture({emitting({0.0f, 0.0f, 0.0f}), glass});
    RenderLight spot;
    spot.type = LightType::Spot;
    spot.position = Vec3(-3.0f, 0.0f, 3.0f);
    spot.direction = glm::normalize(-spot.position);
    spot.intensity = 100.0f;
    spot.innerConeAngle = 0.3f;
    spot.outerConeAngle = 0.4f;
    spot.castsShadow = true;
    fixture.view.lights.push_back(spot);
    fixture.add(1, 0.0f, 0.5f);
    const Color lit = fixture.draw().middle();
    CHECK(lit[0] > 0.1f);
    // Halfway between the light and the middle of the glass, out of the camera's sight of it.
    fixture.view.instances.emplace_back(
        0, glm::rotate(glm::scale(glm::translate(Mat4(1.0f), Vec3(-1.5f, 0.0f, 1.5f)), Vec3(0.3f)),
                       kay::math::radians(-45.0f), Vec3(0.0f, 1.0f, 0.0f)));
    checkColor(fixture.draw().middle(), {0.0f, 0.0f, 0.0f});
    fixture.settings.setPassEnabled("Shadow", false);
    checkColor(fixture.draw().middle(), lit);
}

TEST_CASE("render::Transparent: with the MSAA the inside of the surfaces is the same")
{
    TransparentFixture fixture({emitting(kWall), emitting(kRed, 0.5f)});
    fixture.add(0, -1.0f, 4.0f);
    fixture.add(1, 0.0f, 0.5f);
    const Hdr single = fixture.draw();
    fixture.settings.antiAliasing = AntiAliasing::Msaa;
    const Hdr multisampled = fixture.draw();
    CHECK(fixture.renderer->msaaSamples() == 4);
    checkColor(multisampled.middle(), single.middle(), 0.001);
    checkColor(multisampled.at(5, 5), single.at(5, 5), 0.001);
    // Also when the pass "GBuffer" resolves hdr.
    fixture.settings.setPassEnabled(kay::render::LightingPass::kName, false);
    checkColor(fixture.draw().middle(), over(kRed, 0.5f, kWall));
}

TEST_CASE("render::Transparent: with the TAA a surface that moves is not mixed with its past")
{
    // A wall with black and white stripes, two pixels each, which emits: the neighbors of every pixel are so
    // different that they would accept any history.
    kay::assets::SceneImage stripes;
    stripes.name = "test: stripes";
    constexpr u32 kStripes = 64;
    std::vector<std::byte> pixels;
    for (u32 x = 0; x < kStripes; ++x)
    {
        const std::byte value = x % 2 == 0 ? std::byte{255} : std::byte{0};
        pixels.insert(pixels.end(), {value, value, value, std::byte{255}});
    }
    kay::assets::ImageLoadOptions options;
    options.generateMips = false;
    stripes.image = kay::assets::imageFromPixels(kStripes, 1, std::move(pixels), stripes.name, options);
    Material wall = emitting({1.0f, 1.0f, 1.0f});
    wall.emissiveTexture = 0;
    TransparentFixture fixture({wall, emitting(kRed, 0.7f)}, {stripes});
    fixture.settings.antiAliasing = AntiAliasing::Taa;
    // 3.46 m wide where the camera sees it: the whole image.
    fixture.add(0, 0.0f, 1.7320508f);
    Hdr still;
    for (u32 frame = 0; frame < 32; ++frame)
    {
        still = fixture.draw();
    }

    // The glass crosses the image, 2 pixels a frame, from left to right; its trailing edge is then at 74.
    const f32 step = 2.0f * 2.0f * 1.7320508f * (kCameraDistance - 0.5f) / kCameraDistance / kSize;
    const auto placed = [](f32 x)
    {
        return glm::scale(glm::translate(Mat4(1.0f), Vec3(x, 0.0f, 0.5f)), Vec3(0.3f, 1.0f, 1.0f));
    };
    f32 x = -0.6f;
    fixture.view.instances.emplace_back(1, placed(x));
    Hdr image = fixture.draw();
    for (u32 frame = 0; frame < 24; ++frame)
    {
        fixture.view.instances[1] = RenderInstance(1, placed(x + step), placed(x));
        x += step;
        image = fixture.draw();
    }
    const auto edge = static_cast<u32>(
        (0.5f + 0.5f * (x - 0.3f) / (std::tan(kay::math::radians(30.0f)) * 2.5f)) * static_cast<f32>(kSize));
    CAPTURE(edge);
    REQUIRE(edge > 40u);
    REQUIRE(edge < 100u);
    // Under the glass the wall is still: its history is right for the wall, and not for the glass in front of
    // it. The mean error of the green there is 0.004 with the mask, and 0.02 without (measured).
    f32 covered = 0.0f;
    for (u32 y = 40; y < 88; ++y)
    {
        for (u32 column = edge + 2; column < edge + 22; ++column)
        {
            const f32 expected = kRed[1] * 0.7f + still.at(column, y)[1] * 0.3f;
            covered += std::abs(image.at(column, y)[1] - expected) / (48.0f * 20.0f);
        }
    }
    CAPTURE(covered);
    CHECK(covered < 0.01f);
    // Where it was three to six frames ago, over two whole periods of the stripes: the glass took half of the
    // green away, and nothing of that is left.
    f32 trail = 0.0f;
    for (u32 y = 40; y < 88; ++y)
    {
        for (u32 column = edge - 13; column < edge - 5; ++column)
        {
            trail += (image.at(column, y)[1] - still.at(column, y)[1]) / (48.0f * 8.0f);
        }
    }
    CAPTURE(trail);
    CHECK(std::abs(trail) < 0.02f);
}
