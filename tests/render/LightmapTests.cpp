// SPDX-License-Identifier: MIT
// The lightmaps in the frame: render::GpuLightmaps, which brings their pages to the GPU, and what the
// Renderer makes of them. A white square fills the image, lit only by the light around it, so that a pixel of
// hdr is the luminance of a texel of its lightmap: the illuminance divided by pi. The pages are made here, of
// blocks of one color.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/GpuReflections.h"
#include "kay/render/LightingPass.h"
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
using kay::u16;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::usize;
using kay::assets::BakeMode;
using kay::assets::PixelFormat;
using kay::math::Mat4;
using kay::math::SphericalHarmonics;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::GBufferView;
using kay::render::GpuLightmaps;
using kay::render::LightmapImage;
using kay::render::RenderInstance;
using kay::tests::directionBlock;
using kay::tests::ExpectedErrors;
using kay::tests::lightBlock;

constexpr u32 kSize = 64; // pixels a side of the image
constexpr kay::rhi::Format kOutputFormat = kay::rhi::Format::Rgba8Srgb;
// The object with a lightmap: LightmapPlace::node.
constexpr u32 kNode = 7;
// What the formats lose: the blue of Rg11b10Float has 5 bits after the first.
constexpr f32 kTolerance = 0.035f;

// An image of a page with the blocks in rows, `columns` in each.
[[nodiscard]] std::shared_ptr<kay::assets::Image>
blockImage(PixelFormat format, u32 columns, std::span<const std::array<std::byte, 16>> blocks)
{
    auto image = std::make_shared<kay::assets::Image>();
    image->width = columns * 4;
    image->height = static_cast<u32>(blocks.size()) / columns * 4;
    image->format = format;
    image->colorSpace = kay::assets::ColorSpace::Linear;
    image->levels = kay::assets::imageLevels(format, image->width, image->height, 1);
    image->pixels.resize(blocks.size_bytes());
    std::memcpy(image->pixels.data(), blocks.data(), blocks.size_bytes());
    return image;
}

// The light of a page of 2 x 2 blocks, in lux: each one different in every channel.
constexpr std::array<Vec3, 4> kLights = {Vec3(100.0f, 200.0f, 50.0f), Vec3(400.0f, 30.0f, 120.0f),
                                         Vec3(10.0f, 90.0f, 800.0f), Vec3(250.0f, 250.0f, 250.0f)};

// A page of 8 x 8 texels, for the object kNode: all of it, or the 4 x 4 texels of one block.
struct Page
{
    kay::assets::Lightmaps lightmaps;
    std::shared_ptr<kay::assets::Image> light;
    std::shared_ptr<kay::assets::Image> direction;
};

[[nodiscard]] Page makePage(const std::array<Vec3, 4>& lights, const Vec3& direction = Vec3(0.0f, 0.0f, 1.0f))
{
    Page page;
    page.lightmaps.pages.push_back({8, 8, kay::Guid{1, 2}, kay::Guid{3, 4}});
    page.lightmaps.places.push_back({kNode, 0, 0, 0, 8, 8});
    std::array<std::array<std::byte, 16>, 4> blocks{};
    std::ranges::transform(lights, blocks.begin(), lightBlock);
    page.light = blockImage(PixelFormat::Bc6h, 2, blocks);
    blocks.fill(directionBlock(direction));
    page.direction = blockImage(PixelFormat::Bc7, 2, blocks);
    return page;
}

[[nodiscard]] Page makePage(const Vec3& light, const Vec3& direction = Vec3(0.0f, 0.0f, 1.0f))
{
    return makePage(std::array<Vec3, 4>{light, light, light, light}, direction);
}

// White, and not a metal: lit the same from all around it sends back the light it gets.
[[nodiscard]] kay::assets::Material whiteMaterial()
{
    kay::assets::Material material;
    material.metallicFactor = 0.0f;
    return material;
}

// A square of 2 x 2 meters around the origin that faces +Z, its tangent along +X, with the lightmap's first
// texel in its top-left corner; or without a lightmap. `normalMap`: the color of the normal map, if any.
[[nodiscard]] kay::assets::SceneAsset squareAsset(const kay::assets::Material& material,
                                                  bool withLightmap = true,
                                                  std::optional<std::array<u8, 3>> normalMap = {})
{
    kay::assets::SceneAsset asset;
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "test: square";
    for (const auto& [x, y] :
         {std::pair(0.0f, 0.0f), std::pair(1.0f, 0.0f), std::pair(0.0f, 1.0f), std::pair(1.0f, 1.0f)})
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = {2.0f * x - 1.0f, 1.0f - 2.0f * y, 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        vertex.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
        mesh.vertices.push_back(vertex);
        if (withLightmap)
        {
            mesh.lightmap.uvs.push_back({static_cast<u16>(x * 65535.0f), static_cast<u16>(y * 65535.0f)});
        }
    }
    mesh.lightmap.width = withLightmap ? 8 : 0;
    mesh.lightmap.height = withLightmap ? 8 : 0;
    mesh.indices = {0, 2, 1, 1, 2, 3};
    kay::assets::MeshPart& part = mesh.parts.emplace_back();
    part.indexCount = 6;
    part.material = 0;
    kay::assets::computeBounds(mesh);
    asset.materials.push_back(material);
    if (normalMap)
    {
        kay::assets::ImageLoadOptions options;
        options.colorSpace = kay::assets::ColorSpace::Linear;
        std::vector<std::byte> pixels = {std::byte{(*normalMap)[0]}, std::byte{(*normalMap)[1]},
                                         std::byte{(*normalMap)[2]}, std::byte{255}};
        asset.images.push_back(
            {"test: normal", kay::assets::imageFromPixels(1, 1, std::move(pixels), "test: normal", options)});
        asset.materials[0].normalTexture = 0;
    }
    return asset;
}

// An image read back, RGBA16F, kSize pixels a side.
struct Hdr
{
    std::vector<std::byte> bytes;

    [[nodiscard]] Vec3 at(u32 x, u32 y) const
    {
        std::array<u16, 4> halves{};
        std::memcpy(halves.data(), bytes.data() + (usize{y} * kSize + x) * 8, 8);
        return {kay::math::halfToFloat(halves[0]), kay::math::halfToFloat(halves[1]),
                kay::math::halfToFloat(halves[2])};
    }
    [[nodiscard]] Vec3 middle() const { return at(kSize / 2, kSize / 2); }
};

void checkLight(const Vec3& color, const Vec3& expected, f32 tolerance = kTolerance)
{
    for (int channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(color[channel] == doctest::Approx(expected[channel]).epsilon(tolerance));
    }
}

// A device, its meshes and lightmaps, and a renderer, seen by a camera to which a square at the origin fills
// the image. Nothing lights it but the uniform ambient light, or a lightmap.
struct LightmapFixture
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::render::GpuAssets> assets;
    std::optional<GpuLightmaps> lightmaps;
    std::optional<kay::render::GpuReflections> reflections;
    kay::rhi::TextureHandle output;
    std::optional<kay::render::Renderer> renderer;
    std::optional<kay::render::TexturePool> pool;
    kay::render::RenderView view;
    kay::render::RenderSettings settings;

    LightmapFixture()
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(deviceDesc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        lightmaps.emplace(*device);
        reflections.emplace(*device);
        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kSize;
        outputDesc.height = kSize;
        outputDesc.format = kOutputFormat;
        outputDesc.usage = kay::rhi::TextureUsage::ColorAttachment;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = kOutputFormat;
        desc.extraUsage = kay::rhi::TextureUsage::CopySource;
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        pool.emplace(*device);
        kay::render::Renderer::declarePasses(settings);
        settings.antiAliasing = AntiAliasing::None;
        settings.exposure.mode = kay::render::ExposureMode::Manual;
        settings.ambientLuminance = 2.0f;
        settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);

        view.camera.position = Vec3(0.0f, 0.0f, 1.0f);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(90.0f), 1.0f, 0.1f);
    }

    // The instance is the object `node`.
    void add(const kay::assets::SceneAsset& asset, u32 node, const Mat4& world = Mat4(1.0f))
    {
        const std::optional<u32> first = assets->addAsset(asset);
        REQUIRE(first.has_value());
        view.instances.emplace_back(*first, world).lightmap = node;
    }

    void load(const Page& page)
    {
        const u32 loading = lightmaps->begin(page.lightmaps);
        lightmaps->setImage(loading, 0, LightmapImage::Light, page.light);
        lightmaps->setImage(loading, 0, LightmapImage::Direction, page.direction);
        lightmaps->waitForUploads();
        REQUIRE_FALSE(lightmaps->isLoading());
        REQUIRE_FALSE(lightmaps->isEmpty());
    }

    // A probe that sees `color` everywhere, in a box of 4 meters around `center`.
    void addReflection(const Vec3& color, const Vec3& center)
    {
        kay::assets::ReflectionProbes probes;
        kay::assets::ReflectionProbe& probe = probes.probes.emplace_back();
        probe.position = center;
        probe.center = center;
        probe.halfSize = Vec3(2.0f);
        probe.fade = 0.5f;
        probe.luminance = glm::dot(color, Vec3(0.2126f, 0.7152f, 0.0722f));
        probe.side = 128;
        probe.image = kay::Guid{5, 6};
        reflections->setImage(reflections->begin(probes), 0, kay::tests::evenReflection(color));
        reflections->waitForUploads();
        REQUIRE_FALSE(reflections->isEmpty());
    }

    // FrameResult::image, and in `velocity` the texture of that name if asked for.
    [[nodiscard]] Hdr draw(bool withLightmaps = true, std::vector<std::byte>* velocity = nullptr)
    {
        kay::render::RenderGraph graph;
        const kay::render::GraphTexture target =
            graph.importTexture(output, kay::rhi::TextureState::ColorAttachment, "Output");
        const std::optional<kay::render::FrameResult> frame =
            renderer->addFrame(graph, {target, {kSize, kSize}}, view, *assets, settings, nullptr,
                               {withLightmaps ? &*lightmaps : nullptr, &*reflections});
        REQUIRE(frame.has_value());
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.transition(output, kay::rhi::TextureState::ColorAttachment);
                executed = graph.execute(*pool, commands);
            }));
        REQUIRE(executed);
        std::optional<std::vector<std::byte>> bytes = device->readTexture(graph.texture(frame->image), 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == usize{kSize} * kSize * 8);
        if (velocity != nullptr)
        {
            REQUIRE(frame->velocity.isValid());
            std::optional<std::vector<std::byte>> read =
                device->readTexture(graph.texture(frame->velocity), 0);
            REQUIRE(read.has_value());
            *velocity = std::move(*read);
        }
        return Hdr{std::move(*bytes)};
    }
};

// The four blocks of kLights, each in its quarter of the image.
void checkQuarters(const Hdr& image)
{
    for (u32 i = 0; i < 4; ++i)
    {
        CAPTURE(i);
        checkLight(image.at(i % 2 == 0 ? 16 : 48, i / 2 == 0 ? 16 : 48), kLights[i] / kay::math::kPi);
    }
}

} // namespace

TEST_CASE("render::GpuLightmaps: in use when all their images are there")
{
    LightmapFixture fixture;
    GpuLightmaps& lightmaps = *fixture.lightmaps;
    CHECK(lightmaps.isEmpty());
    CHECK_FALSE(lightmaps.isLoading());
    CHECK_FALSE(lightmaps.places().isValid());
    CHECK(lightmaps.find(kNode) == 0);

    Page page = makePage(kLights);
    page.lightmaps.places = {{3, 0, 0, 0, 4, 8}, {kNode, 0, 4, 0, 4, 4}};
    const u32 first = lightmaps.begin(page.lightmaps);
    lightmaps.setImage(first, 0, LightmapImage::Light, page.light);
    lightmaps.waitForUploads();
    CHECK(lightmaps.isLoading());
    CHECK(lightmaps.isEmpty());
    CHECK(lightmaps.find(kNode) == 0);
    lightmaps.setImage(first, 0, LightmapImage::Direction, page.direction);
    CHECK(lightmaps.isLoading());
    lightmaps.waitForUploads();
    CHECK_FALSE(lightmaps.isLoading());
    CHECK_FALSE(lightmaps.isEmpty());
    CHECK(lightmaps.places().isValid());
    CHECK(lightmaps.find(3) == 1);
    CHECK(lightmaps.find(kNode) == 2);
    CHECK(lightmaps.find(0) == 0);
    CHECK(lightmaps.find(4) == 0);

    // Others take their place, but only once they are complete.
    page.lightmaps.places = {{9, 0, 0, 0, 8, 8}};
    const u32 second = lightmaps.begin(page.lightmaps);
    CHECK(second != first);
    lightmaps.setImage(second, 0, LightmapImage::Light, page.light);
    lightmaps.waitForUploads();
    CHECK(lightmaps.find(9) == 0);
    CHECK(lightmaps.find(kNode) == 2);
    SUBCASE("they come")
    {
        lightmaps.setImage(second, 0, LightmapImage::Direction, page.direction);
        lightmaps.waitForUploads();
        CHECK(lightmaps.find(9) == 1);
        CHECK(lightmaps.find(kNode) == 0);
    }
    SUBCASE("one that cannot be read gives them up, and those in use stay")
    {
        {
            const ExpectedErrors expected;
            lightmaps.setImage(second, 0, LightmapImage::Direction, nullptr);
        }
        CHECK_FALSE(lightmaps.isLoading());
        CHECK(lightmaps.find(kNode) == 2);
        // What comes afterwards for them is ignored.
        lightmaps.setImage(second, 0, LightmapImage::Direction, page.direction);
        lightmaps.waitForUploads();
        CHECK(lightmaps.find(9) == 0);
    }
    SUBCASE("so does one of another kind, of another size or with more levels")
    {
        std::shared_ptr<const kay::assets::Image> wrong;
        SUBCASE("kind")
        {
            wrong = page.light;
        }
        SUBCASE("size")
        {
            const std::array<std::array<std::byte, 16>, 2> blocks{};
            wrong = blockImage(PixelFormat::Bc7, 2, blocks);
        }
        SUBCASE("levels")
        {
            auto image = std::make_shared<kay::assets::Image>(*page.direction);
            image->levels = kay::assets::imageLevels(PixelFormat::Bc7, 8, 8, 2);
            image->pixels.resize(image->levels[1].offset + image->levels[1].size);
            wrong = image;
        }
        {
            const ExpectedErrors expected;
            lightmaps.setImage(second, 0, LightmapImage::Direction, wrong);
        }
        CHECK_FALSE(lightmaps.isLoading());
        CHECK(lightmaps.find(kNode) == 2);
    }
    SUBCASE("a third begin gives up the second")
    {
        const u32 third = lightmaps.begin(page.lightmaps);
        lightmaps.setImage(second, 0, LightmapImage::Direction, page.direction); // ignored
        lightmaps.setImage(third, 0, LightmapImage::Direction, page.direction);
        lightmaps.waitForUploads();
        CHECK(lightmaps.isLoading());
        CHECK(lightmaps.find(kNode) == 2);
        lightmaps.setImage(third, 0, LightmapImage::Light, page.light);
        lightmaps.waitForUploads();
        CHECK(lightmaps.find(9) == 1);
    }
    SUBCASE("none at all take away those in use")
    {
        static_cast<void>(lightmaps.begin({}));
        CHECK(lightmaps.isLoading());
        CHECK(lightmaps.find(kNode) == 2);
        lightmaps.update();
        CHECK_FALSE(lightmaps.isLoading());
        CHECK(lightmaps.isEmpty());
        CHECK_FALSE(lightmaps.places().isValid());
        lightmaps.update();
        CHECK(lightmaps.isEmpty());
    }
    SUBCASE("moved elsewhere, and destroyed while they load")
    {
        GpuLightmaps moved = std::move(lightmaps);
        CHECK(moved.isLoading());
        CHECK(moved.find(kNode) == 2);
        GpuLightmaps other(*fixture.device);
        moved = std::move(other);
        CHECK(moved.isEmpty());
        lightmaps = std::move(moved);
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: a surface shows the light of its lightmap")
{
    LightmapFixture fixture;
    fixture.add(squareAsset(whiteMaterial()), kNode);
    fixture.load(makePage(kLights));
    SUBCASE("without antialiasing") {}
    SUBCASE("with the MSAA")
    {
        fixture.settings.antiAliasing = AntiAliasing::Msaa;
    }
    SUBCASE("with the TAA")
    {
        fixture.settings.antiAliasing = AntiAliasing::Taa;
    }
    SUBCASE("an alpha mask")
    {
        kay::assets::Material material = whiteMaterial();
        material.alphaMode = kay::assets::AlphaMode::Mask;
        fixture.view.instances.clear();
        fixture.add(squareAsset(material), kNode);
    }
    SUBCASE("an alpha mask with the MSAA")
    {
        kay::assets::Material material = whiteMaterial();
        material.alphaMode = kay::assets::AlphaMode::Mask;
        fixture.view.instances.clear();
        fixture.add(squareAsset(material), kNode);
        fixture.settings.antiAliasing = AntiAliasing::Msaa;
    }
    checkQuarters(fixture.draw());
    CHECK(fixture.renderer->showsLightmaps());
    checkQuarters(fixture.draw());

    // Without them, the uniform ambient light; the same image whether they are off or not there.
    const Hdr absent = fixture.draw(false);
    CHECK_FALSE(fixture.renderer->showsLightmaps());
    checkLight(absent.at(16, 16), Vec3(2.0f), 0.002f);
    fixture.settings.lightmaps = false;
    const Hdr off = fixture.draw();
    CHECK_FALSE(fixture.renderer->showsLightmaps());
    if (fixture.settings.antiAliasing != AntiAliasing::Taa) // whose history goes on
    {
        CHECK((off.bytes == absent.bytes));
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE(
    "render::Renderer: each object reads its place of the page, and those without one the ambient light")
{
    LightmapFixture fixture;
    const Mat4 half = glm::scale(Mat4(1.0f), Vec3(0.5f));
    const auto quarter = [&half](f32 x, f32 y)
    {
        return glm::translate(Mat4(1.0f), Vec3(x, y, 0.0f)) * half;
    };
    const kay::assets::SceneAsset square = squareAsset(whiteMaterial());
    fixture.add(square, kNode, quarter(-0.5f, 0.5f));
    fixture.add(square, 3, quarter(0.5f, 0.5f));
    fixture.add(square, 8, quarter(-0.5f, -0.5f));                             // not in the table
    fixture.add(squareAsset(whiteMaterial(), false), 9, quarter(0.5f, -0.5f)); // a mesh without a layout
    Page page = makePage(kLights);
    page.lightmaps.places = {{3, 0, 0, 4, 4, 4}, {kNode, 0, 4, 0, 4, 4}, {9, 0, 4, 4, 4, 4}};
    fixture.load(page);
    const auto check = [](const Hdr& image)
    {
        checkLight(image.at(16, 16), kLights[1] / kay::math::kPi);
        checkLight(image.at(48, 16), kLights[2] / kay::math::kPi);
        checkLight(image.at(16, 48), Vec3(2.0f), 0.002f);
        checkLight(image.at(48, 48), Vec3(2.0f), 0.002f);
    };
    check(fixture.draw());
    // The lightmap goes with the object, wherever it is.
    std::swap(fixture.view.instances[0], fixture.view.instances[3]);
    check(fixture.draw());

    // The view shows the light alone, and nothing where there is no lightmap.
    fixture.settings.gbufferView = GBufferView::Lightmap;
    const Hdr shown = fixture.draw();
    checkLight(shown.at(16, 16), kLights[1] / kay::math::kPi);
    checkLight(shown.at(48, 16), kLights[2] / kay::math::kPi);
    CHECK((shown.at(16, 48) == Vec3(0.0f)));
    CHECK((shown.at(48, 48) == Vec3(0.0f)));
    const Hdr without = fixture.draw(false);
    CHECK((without.at(16, 16) == Vec3(0.0f)));
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: a lightmap with the same light everywhere is a uniform ambient light")
{
    // For any material: the two images come from the same formula.
    LightmapFixture fixture;
    kay::assets::Material material;
    SUBCASE("white") {}
    SUBCASE("a smooth colored metal")
    {
        material.baseColorFactor = {0.9f, 0.4f, 0.1f, 1.0f};
        material.roughnessFactor = 0.3f;
    }
    SUBCASE("a colored varnish")
    {
        material.metallicFactor = 0.0f;
        material.baseColorFactor = {0.1f, 0.5f, 0.3f, 1.0f};
        material.roughnessFactor = 0.2f;
    }
    fixture.add(squareAsset(material), kNode);
    // A wall that the ambient occlusion darkens the square next to.
    fixture.add(squareAsset(whiteMaterial()), kNode,
                glm::rotate(glm::translate(Mat4(1.0f), Vec3(-0.8f, 0.0f, 0.0f)), kay::math::radians(90.0f),
                            Vec3(0.0f, 1.0f, 0.0f)));
    fixture.settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, true);
    fixture.settings.ambientLuminance = 32.0f;
    fixture.load(makePage(Vec3(32.0f * kay::math::kPi)));
    const Hdr baked = fixture.draw();
    const Hdr uniform = fixture.draw(false);
    f32 worst = 0.0f;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const Vec3 expected = uniform.at(x, y);
            const Vec3 error = glm::abs(baked.at(x, y) - expected) / glm::max(expected, Vec3(1e-3f));
            worst = std::max({worst, error.x, error.y, error.z});
        }
    }
    CHECK(worst < kTolerance);
    CHECK(uniform.at(8, 32).y < 0.9f * uniform.at(56, 32).y); // the occlusion is there
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: the light of a lightmap and the normal maps")
{
    LightmapFixture fixture;
    // The normal map leans toward +X: (0.6, 0, 0.8).
    const std::array<u8, 3> leaning = {204, 128, 230};
    const Vec3 light(300.0f);
    Vec3 direction(0.0f, 0.0f, 1.0f);
    f32 factor = 1.0f;
    Mat4 world(1.0f);
    bool backSide = false;
    SUBCASE("a lamp on that side lights it more")
    {
        direction = Vec3(0.6f, 0.0f, 0.8f);
        factor = 1.0f / 0.8f;
    }
    SUBCASE("a lamp on the other side less")
    {
        direction = Vec3(-0.6f, 0.0f, 0.8f);
        factor = (0.8f * 0.8f - 0.6f * 0.6f) / 0.8f;
    }
    SUBCASE("one behind the leaning surface not at all")
    {
        direction = Vec3(-0.96f, 0.0f, 0.28f);
        factor = 0.0f;
    }
    SUBCASE("one in front less, by its cosine")
    {
        factor = 0.8f;
    }
    SUBCASE("a light from half of the space loses what goes out of sight")
    {
        direction = Vec3(0.0f, 0.0f, 2.0f / 3.0f);
        factor = 0.9f;
    }
    SUBCASE("a light from everywhere stays the same")
    {
        direction = Vec3(0.0f);
    }
    SUBCASE("one that only grazes the surface does not become a dazzling one")
    {
        direction = Vec3(1.0f, 0.0f, 0.0f);
        factor = 4.0f;
    }
    SUBCASE("the directions are of the world, and the object can turn")
    {
        // Half a turn around the axis toward the camera: the map leans toward -X.
        world = glm::rotate(world, kay::math::radians(180.0f), Vec3(0.0f, 0.0f, 1.0f));
        direction = Vec3(-0.6f, 0.0f, 0.8f);
        factor = 1.0f / 0.8f;
    }
    SUBCASE("the back of a thin surface has the light of its front")
    {
        world = glm::rotate(world, kay::math::radians(180.0f), Vec3(0.0f, 1.0f, 0.0f));
        backSide = true;
        // The front looks at -Z, and the light comes from there.
        direction = Vec3(0.0f, 0.0f, -1.0f);
        factor = 0.8f;
    }
    kay::assets::Material material = whiteMaterial();
    material.doubleSided = backSide;
    fixture.add(squareAsset(material, true, leaning), kNode, world);
    fixture.load(makePage(light, direction));
    const Vec3 detailed = fixture.draw().middle();
    if (factor == 0.0f)
    {
        CHECK(detailed.x < 0.03f * light.x / kay::math::kPi);
    }
    else
    {
        checkLight(detailed, light * factor / kay::math::kPi, 0.05f);
    }

    // Without a normal map the direction does not count.
    fixture.view.instances.clear();
    fixture.add(squareAsset(material), kNode, world);
    checkLight(fixture.draw().middle(), light / kay::math::kPi);
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: the lamps that are all in the lightmaps light nothing more")
{
    LightmapFixture fixture;
    fixture.add(squareAsset(whiteMaterial()), kNode);
    fixture.load(makePage(Vec3(100.0f)));
    const f32 indirect = 100.0f / kay::math::kPi;
    const auto lamp = [](BakeMode mode)
    {
        kay::render::RenderLight light;
        light.type = kay::assets::LightType::Directional;
        light.intensity = 100.0f;
        light.bakeMode = mode;
        return light;
    };
    const f32 ambient = fixture.draw(false).middle().x;

    for (const BakeMode mode : {BakeMode::Mixed, BakeMode::Realtime})
    {
        fixture.view.lights = {lamp(mode)};
        CHECK(fixture.draw().middle().x > indirect + 20.0f);
        CHECK(fixture.renderer->lightCount() == 1);
        CHECK(fixture.renderer->shadedLightCount() == 1);
    }
    fixture.view.lights = {lamp(BakeMode::Baked)};
    checkLight(fixture.draw().middle(), Vec3(indirect));
    CHECK(fixture.renderer->lightCount() == 1);
    CHECK(fixture.renderer->shadedLightCount() == 0);
    // Without the lightmaps it is a light as any other.
    const f32 all = fixture.draw(false).middle().x;
    CHECK(all > ambient + 20.0f);
    CHECK(fixture.renderer->shadedLightCount() == 1);
    fixture.settings.lightmaps = false;
    CHECK(fixture.draw().middle().x == all);
    fixture.settings.lightmaps = true;

    // Among others, those stay.
    fixture.view.lights = {lamp(BakeMode::Baked), lamp(BakeMode::Mixed), lamp(BakeMode::Baked)};
    const f32 mixed = fixture.draw().middle().x;
    CHECK(fixture.renderer->lightCount() == 3);
    CHECK(fixture.renderer->shadedLightCount() == 1);
    fixture.view.lights = {lamp(BakeMode::Mixed)};
    CHECK(fixture.draw().middle().x == mixed);
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: an object without a lightmap has the light around it, another on each side")
{
    LightmapFixture fixture;
    // Three lamps as the harmonics have them: a red one in front of the square, a blue one behind it, and a
    // green one on its right.
    SphericalHarmonics lamps;
    kay::math::addLight(lamps, Vec3(0.0f, 0.0f, 1.0f), Vec3(300.0f, 0.0f, 0.0f));
    kay::math::addLight(lamps, Vec3(0.0f, 0.0f, -1.0f), Vec3(0.0f, 0.0f, 200.0f));
    kay::math::addLight(lamps, Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 100.0f, 0.0f));
    const SphericalHarmonics around = kay::math::illuminanceFrom(lamps);
    Vec3 normal(0.0f, 0.0f, 1.0f);
    Mat4 world(1.0f);
    f32 alpha = 1.0f;
    kay::assets::Material material = whiteMaterial();
    SUBCASE("the front") {}
    SUBCASE("turned toward the green one, as far as the camera sees it")
    {
        world = glm::rotate(world, kay::math::radians(40.0f), Vec3(0.0f, 1.0f, 0.0f));
        normal = Vec3(world[2]);
    }
    SUBCASE("the back of a thin surface has the light of its side")
    {
        // The front looks at -Z, the camera sees the back.
        world = glm::rotate(world, kay::math::radians(180.0f), Vec3(0.0f, 1.0f, 0.0f));
        material.doubleSided = true;
    }
    SUBCASE("with the MSAA")
    {
        fixture.settings.antiAliasing = AntiAliasing::Msaa;
    }
    SUBCASE("with the TAA, moving")
    {
        fixture.settings.antiAliasing = AntiAliasing::Taa;
    }
    SUBCASE("an alpha mask")
    {
        material.alphaMode = kay::assets::AlphaMode::Mask;
    }
    SUBCASE("a glass")
    {
        material.alphaMode = kay::assets::AlphaMode::Blend;
        alpha = 0.5f;
        material.baseColorFactor[3] = alpha;
    }
    fixture.load(makePage(kLights));
    fixture.add(squareAsset(material), 0, world);
    fixture.view.instances[0].previousWorld = glm::translate(world, Vec3(0.001f, 0.0f, 0.0f));
    // The second of the list; the first must not be taken for it.
    fixture.view.ambientLights = {SphericalHarmonics{}, around};
    fixture.view.instances[0].ambientLight = 2;
    const Vec3 luminance = glm::max(kay::math::valueAt(around, normal), Vec3(0.0f)) / kay::math::kPi;
    REQUIRE(luminance.x > 50.0f);
    const auto check = [&](const Vec3& color, const Vec3& expected)
    {
        for (int channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            CHECK(std::abs(color[channel] - expected[channel] * alpha) < 1.0f);
        }
    };
    check(fixture.draw().middle(), luminance);

    // Off, and in a frame without lightmaps, the uniform ambient light.
    const Vec3 uniform(fixture.settings.ambientLuminance);
    fixture.settings.antiAliasing = fixture.settings.antiAliasing == AntiAliasing::Taa
                                        ? AntiAliasing::None // without the history
                                        : fixture.settings.antiAliasing;
    checkLight(fixture.draw(false).middle(), uniform * alpha, 0.002f);
    fixture.settings.lightProbes = false;
    checkLight(fixture.draw().middle(), uniform * alpha, 0.002f);
    fixture.settings.lightProbes = true;
    // Of the light around it, as of the other, the pass "Lighting" makes what one sees.
    fixture.settings.setPassEnabled(kay::render::LightingPass::kName, false);
    CHECK((fixture.draw().middle() == Vec3(0.0f)));
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: the light around an object, its lightmap, and no light at all")
{
    LightmapFixture fixture;
    fixture.load(makePage(Vec3(100.0f)));
    fixture.add(squareAsset(whiteMaterial()), kNode);
    SphericalHarmonics around;
    around.coefficients[0] = Vec3(1000.0f);
    fixture.view.ambientLights = {around, SphericalHarmonics{}};
    // The lightmap comes first.
    fixture.view.instances[0].ambientLight = 1;
    checkLight(fixture.draw().middle(), Vec3(100.0f / kay::math::kPi));
    fixture.view.instances[0].lightmap = 0;
    checkLight(fixture.draw().middle(), Vec3(1000.0f * 0.282095f / kay::math::kPi));
    // In the dark it is dark, and the uniform light does not come back.
    fixture.view.instances[0].ambientLight = 2;
    CHECK(fixture.draw().middle().x < 1e-3f);
    // The view of the lightmaps shows this light too.
    fixture.settings.gbufferView = GBufferView::Lightmap;
    fixture.view.instances[0].ambientLight = 1;
    checkLight(fixture.draw().middle(), Vec3(1000.0f * 0.282095f / kay::math::kPi));
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: the velocity is the same with the lightmaps")
{
    LightmapFixture fixture;
    fixture.add(squareAsset(whiteMaterial()), kNode);
    fixture.load(makePage(kLights));
    SUBCASE("the view of it, of an object that moves")
    {
        fixture.view.instances[0].previousWorld = glm::translate(Mat4(1.0f), Vec3(0.02f, 0.01f, 0.0f));
        fixture.settings.gbufferView = GBufferView::Velocity;
        const Hdr with = fixture.draw();
        const Hdr without = fixture.draw(false);
        CHECK((with.bytes == without.bytes));
        CHECK((with.middle() != Vec3(0.0f)));
    }
    SUBCASE("with the TAA, what does not move leaves it alone")
    {
        fixture.settings.antiAliasing = AntiAliasing::Taa;
        fixture.view.camera.previousClipFromWorld = fixture.view.camera.projection * fixture.view.camera.view;
        std::vector<std::byte> velocity;
        checkQuarters(fixture.draw(true, &velocity));
        std::array<u16, 2> halves{};
        REQUIRE(velocity.size() == usize{kSize} * kSize * sizeof(halves));
        std::memcpy(halves.data(), velocity.data() + velocity.size() / 2, sizeof(halves));
        CHECK(kay::math::halfToFloat(halves[0]) == kay::render::kVelocityFromDepth);
        for (u32 frame = 0; frame < 4; ++frame)
        {
            checkQuarters(fixture.draw());
        }
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::Renderer: a mirror shows the reflection probe of its room, a matte surface its lightmap")
{
    LightmapFixture fixture;
    const Vec3 light(100.0f, 200.0f, 50.0f);
    const Vec3 room(40.0f, 10.0f, 90.0f);
    fixture.load(makePage(light));
    kay::assets::Material mirror;
    mirror.metallicFactor = 1.0f;
    mirror.roughnessFactor = 0.0f;
    SUBCASE("opaque") {}
    SUBCASE("drawn after the others, with what is transparent")
    {
        mirror.alphaMode = kay::assets::AlphaMode::Blend;
    }
    const bool isTransparent = mirror.alphaMode == kay::assets::AlphaMode::Blend;
    fixture.add(squareAsset(mirror), isTransparent ? 0 : kNode);

    // Without probes a mirror has the light around it, as if that came from everywhere.
    const Vec3 around = isTransparent ? Vec3(fixture.settings.ambientLuminance) : light / kay::math::kPi;
    checkLight(fixture.draw().middle(), around);
    CHECK(fixture.renderer->reflectionCount() == 0);

    fixture.addReflection(room, Vec3(0.0f));
    checkLight(fixture.draw().middle(), room);
    CHECK(fixture.renderer->reflectionCount() == 1);

    // They go with the lightmaps, which the same bake has made, and have a switch of their own.
    checkLight(fixture.draw(false).middle(), Vec3(fixture.settings.ambientLuminance));
    CHECK(fixture.renderer->reflectionCount() == 0);
    fixture.settings.reflectionProbes = false;
    checkLight(fixture.draw().middle(), around);
    CHECK(fixture.renderer->reflectionCount() == 0);
    fixture.settings.reflectionProbes = true;

    // The probe of another room, behind the camera: it is not even in the list.
    fixture.addReflection(room, Vec3(0.0f, 0.0f, 20.0f));
    checkLight(fixture.draw().middle(), around);
    CHECK(fixture.renderer->reflectionCount() == 0);

    // What is as rough as it can be has nothing of a probe.
    fixture.addReflection(room, Vec3(0.0f));
    fixture.view.instances.clear();
    fixture.add(squareAsset(whiteMaterial()), kNode);
    checkLight(fixture.draw().middle(), light / kay::math::kPi);
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::gbufferBytes: the light of the lightmaps counts for each sample")
{
    LightmapFixture fixture;
    const kay::rhi::Format format = kay::render::gbufferIndirectFormat(*fixture.device);
    CHECK(fixture.device->canDrawInto(format));
    const u64 perPixel = kay::rhi::formatBytesPerPixel(format);
    for (const u32 samples : {1u, 4u})
    {
        CHECK(kay::render::gbufferBytes({10, 10}, true, samples, format) ==
              kay::render::gbufferBytes({10, 10}, true, samples) + 100 * samples * perPixel);
    }
}
