// SPDX-License-Identifier: MIT
// GBufferView::LightmapUv, which LightmapViewPass draws: squares that fill the image, so that each pixel is
// in a known texel of their lightmap. And the uvs of the lightmaps in GpuAssets.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GBufferViewPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/LightmapViewPass.h"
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
using kay::u16;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::GBufferView;

constexpr u32 kSize = 64;
constexpr kay::rhi::Format kOutputFormat = kay::rhi::Format::Rgba8Srgb;

using Color = std::array<u8, 3>; // as the screen shows it

constexpr Color kBlack = {0, 0, 0};
constexpr Color kNoLayout = {89, 0, 0};

[[nodiscard]] u32 brightness(const Color& color)
{
    return u32{color[0]} + color[1] + color[2];
}

// An image read back, kSize pixels a side.
struct Image
{
    std::vector<std::byte> bytes;

    [[nodiscard]] Color at(u32 x, u32 y) const
    {
        const usize first = (usize{y} * kSize + x) * 4;
        return {std::to_integer<u8>(bytes[first]), std::to_integer<u8>(bytes[first + 1]),
                std::to_integer<u8>(bytes[first + 2])};
    }
};

// A square of 2 x 2 meters around the origin that faces +Z, whose lightmap has width x height texels, the
// first one in its top-left corner; 0: without a layout.
[[nodiscard]] kay::assets::SceneMesh square(u32 width, u32 height, u32 material = 0)
{
    kay::assets::SceneMesh mesh;
    mesh.name = "test: square";
    for (const auto& [x, y] :
         {std::pair(0.0f, 0.0f), std::pair(1.0f, 0.0f), std::pair(0.0f, 1.0f), std::pair(1.0f, 1.0f)})
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = {2.0f * x - 1.0f, 1.0f - 2.0f * y, 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        mesh.vertices.push_back(vertex);
        if (width != 0)
        {
            mesh.lightmap.uvs.push_back({static_cast<u16>(x * 65535.0f), static_cast<u16>(y * 65535.0f)});
        }
    }
    mesh.lightmap.width = width;
    mesh.lightmap.height = height;
    mesh.indices = {0, 2, 1, 1, 2, 3};
    kay::assets::MeshPart& part = mesh.parts.emplace_back();
    part.indexCount = 6;
    part.material = material;
    kay::assets::computeBounds(mesh);
    return mesh;
}

// With the material 0, opaque.
[[nodiscard]] kay::assets::SceneAsset assetOf(kay::assets::SceneMesh mesh)
{
    kay::assets::SceneAsset asset;
    asset.materials.emplace_back();
    asset.meshes.push_back(std::move(mesh));
    return asset;
}

// A device, its meshes and a renderer that shows the view, seen by a camera to which a square at the origin
// fills the image.
struct LightmapViewFixture
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::render::GpuAssets> assets;
    kay::rhi::TextureHandle output;
    std::optional<kay::render::Renderer> renderer;
    std::optional<kay::render::TexturePool> pool;
    kay::render::RenderView view;
    kay::render::RenderSettings settings;
    std::vector<std::string> passes; // of the last frame

    LightmapViewFixture()
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(deviceDesc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kSize;
        outputDesc.height = kSize;
        outputDesc.format = kOutputFormat;
        outputDesc.usage = kay::rhi::TextureUsage::ColorAttachment | kay::rhi::TextureUsage::CopySource;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = kOutputFormat;
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        pool.emplace(*device);
        kay::render::Renderer::declarePasses(settings);
        settings.gbufferView = GBufferView::LightmapUv;
        settings.dithering = false;

        view.camera.position = Vec3(0.0f, 0.0f, 1.0f);
        view.camera.view = kay::math::lookAt(view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
        view.camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(90.0f), 1.0f, 0.1f);
    }

    [[nodiscard]] u32 load(const kay::assets::SceneAsset& asset)
    {
        const std::optional<u32> first = assets->addAsset(asset);
        REQUIRE(first.has_value());
        return *first;
    }

    void add(u32 mesh, const Mat4& world = Mat4(1.0f), u32 id = 0)
    {
        view.instances.emplace_back(mesh, world).id = id;
    }

    [[nodiscard]] Image draw()
    {
        kay::render::RenderGraph graph;
        const kay::render::GraphTexture target =
            graph.importTexture(output, kay::rhi::TextureState::ColorAttachment, "Output");
        REQUIRE(renderer->addFrame(graph, {target, {kSize, kSize}}, view, *assets, settings).has_value());
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.transition(output, kay::rhi::TextureState::ColorAttachment);
                executed = graph.execute(*pool, commands);
            }));
        REQUIRE(executed);
        passes.clear();
        for (u32 pass = 0; pass < graph.passCount(); ++pass)
        {
            passes.emplace_back(graph.passName(pass));
        }
        std::optional<std::vector<std::byte>> bytes = device->readTexture(output, 0);
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == usize{kSize} * kSize * 4);
        return Image{std::move(*bytes)};
    }

    [[nodiscard]] bool hasPass(std::string_view name) const
    {
        return std::ranges::find(passes, name) != passes.end();
    }
};

// The image is a checkerboard of width x height squares, a light one in the top-left corner.
void checkSquares(const Image& image, u32 width, u32 height)
{
    const u32 pixelsX = kSize / width;
    const u32 pixelsY = kSize / height;
    const Color light = image.at(pixelsX / 2, pixelsY / 2);
    const Color dark = image.at(pixelsX + pixelsX / 2, pixelsY / 2);
    CHECK(brightness(light) > 2 * brightness(dark));
    CHECK(brightness(dark) > 0);
    u32 wrong = 0;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            const bool even = (x / pixelsX + y / pixelsY) % 2 == 0;
            // A rounding at the edge between two squares may mix them a little.
            const Color color = image.at(x, y);
            const Color& expected = even ? light : dark;
            for (usize channel = 0; channel < color.size(); ++channel)
            {
                const int difference = int{color[channel]} - int{expected[channel]};
                wrong += difference > 4 || difference < -4 ? 1u : 0u;
            }
        }
    }
    CHECK(wrong == 0);
}

} // namespace

TEST_CASE("render::LightmapViewPass: a checkerboard with a square for each texel")
{
    LightmapViewFixture fixture;
    u32 width = 8;
    u32 height = 8;
    SUBCASE("as many on both sides") {}
    SUBCASE("more across")
    {
        height = 4;
    }
    SUBCASE("more down")
    {
        width = 2;
        height = 16;
    }
    SUBCASE("with the MSAA, which changes nothing")
    {
        fixture.settings.antiAliasing = AntiAliasing::Msaa;
    }
    SUBCASE("without antialiasing")
    {
        fixture.settings.antiAliasing = AntiAliasing::None;
    }
    fixture.add(fixture.load(assetOf(square(width, height))));
    checkSquares(fixture.draw(), width, height);
    CHECK(fixture.hasPass(kay::render::LightmapViewPass::kName));
    CHECK_FALSE(fixture.hasPass(kay::render::GBufferViewPass::kName));
    CHECK(fixture.renderer->systemMemoryBytes() > 0);

    // The other views do without the pass.
    for (const GBufferView view : {GBufferView::Final, GBufferView::Albedo})
    {
        fixture.settings.gbufferView = view;
        static_cast<void>(fixture.draw());
        CHECK_FALSE(fixture.hasPass(kay::render::LightmapViewPass::kName));
        CHECK(fixture.hasPass(kay::render::GBufferViewPass::kName) == (view == GBufferView::Albedo));
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::LightmapViewPass: texels smaller than a pixel fade into their average")
{
    LightmapViewFixture fixture;
    fixture.add(fixture.load(assetOf(square(8, 8))));
    fixture.add(fixture.load(assetOf(square(1000, 1000))));
    std::swap(fixture.view.instances[0], fixture.view.instances[1]);
    const kay::render::RenderInstance coarse = fixture.view.instances.back();
    fixture.view.instances.pop_back();
    const Image fine = fixture.draw();
    fixture.view.instances = {coarse};
    const Image squares = fixture.draw();
    const u32 average = (brightness(squares.at(4, 4)) + brightness(squares.at(12, 4))) / 2;
    u32 least = brightness(fine.at(0, 0));
    u32 most = least;
    for (u32 y = 0; y < kSize; ++y)
    {
        for (u32 x = 0; x < kSize; ++x)
        {
            least = std::min(least, brightness(fine.at(x, y)));
            most = std::max(most, brightness(fine.at(x, y)));
        }
    }
    CHECK(most - least <= 6); // of 765
    CHECK(least + 6 >= average);
    CHECK(most <= average + 6);
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::LightmapViewPass: a mesh without a layout is flat dark red, and the background black")
{
    LightmapViewFixture fixture;
    const u32 mesh = fixture.load(assetOf(square(0, 0)));
    CHECK_FALSE(fixture.assets->mesh(mesh).lightmapUvs.isValid());
    CHECK(fixture.assets->mesh(mesh).lightmapWidth == 0);
    // Half as large, and turned, so that a shading would show.
    fixture.add(mesh, glm::rotate(glm::scale(Mat4(1.0f), Vec3(0.5f)), 0.5f, Vec3(0.0f, 1.0f, 0.0f)));
    const Image image = fixture.draw();
    CHECK((image.at(32, 32) == kNoLayout));
    CHECK((image.at(24, 38) == kNoLayout));
    CHECK((image.at(2, 2) == kBlack));
    CHECK((image.at(61, 32) == kBlack));
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::LightmapViewPass: each instance has its own tint, whoever else is in the image")
{
    LightmapViewFixture fixture;
    const u32 mesh = fixture.load(assetOf(square(1, 1)));
    const Mat4 half = glm::scale(Mat4(1.0f), Vec3(0.5f));
    // Two next to each other, for each pair of numbers that follow each other.
    for (u32 id = 0; id < 8; ++id)
    {
        CAPTURE(id);
        fixture.view.instances.clear();
        fixture.add(mesh, glm::translate(Mat4(1.0f), Vec3(-0.5f, 0.0f, 0.0f)) * half, id);
        fixture.add(mesh, glm::translate(Mat4(1.0f), Vec3(0.5f, 0.0f, 0.0f)) * half, id + 1);
        const Image both = fixture.draw();
        const Color left = both.at(16, 32);
        const Color right = both.at(48, 32);
        int difference = 0;
        for (usize channel = 0; channel < left.size(); ++channel)
        {
            difference = std::max(difference, std::abs(int{left[channel]} - int{right[channel]}));
        }
        CHECK(difference > 40);
        // The list of the instances changes with what the camera sees: the tint does not.
        fixture.view.instances.erase(fixture.view.instances.begin());
        const Image one = fixture.draw();
        CHECK((one.at(16, 32) == kBlack));
        CHECK((one.at(48, 32) == right));
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::LightmapViewPass: the alpha masks, both sides, the mirrored meshes and the depth")
{
    LightmapViewFixture fixture;
    kay::assets::SceneAsset asset;
    for (const f32 alpha : {1.0f, 0.2f})
    {
        kay::assets::Material& material = asset.materials.emplace_back();
        material.baseColorFactor[3] = alpha;
        material.alphaMode = kay::assets::AlphaMode::Mask;
        material.alphaCutoff = 0.5f;
    }
    asset.materials.emplace_back().doubleSided = true;
    asset.materials.emplace_back().alphaMode = kay::assets::AlphaMode::Blend;
    for (u32 material = 0; material < asset.materials.size(); ++material)
    {
        asset.meshes.push_back(square(8, 8, material));
    }
    asset.meshes.push_back(square(8, 8, 4)); // the default material: one side, opaque
    const u32 first = fixture.load(asset);
    const auto drawOne = [&](u32 mesh, const Mat4& world)
    {
        fixture.view.instances.clear();
        fixture.add(first + mesh, world);
        return fixture.draw();
    };
    const Mat4 facing(1.0f);
    const Mat4 away = glm::rotate(Mat4(1.0f), kay::math::radians(180.0f), Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 mirrored = glm::scale(Mat4(1.0f), Vec3(1.0f, -1.0f, 1.0f));
    checkSquares(drawOne(0, facing), 8, 8);
    CHECK((drawOne(1, facing).at(32, 32) == kBlack)); // cut away
    CHECK((drawOne(2, away).at(32, 32) != kBlack));
    CHECK((drawOne(3, facing).at(32, 32) == kBlack)); // transparent: no lightmap
    CHECK((drawOne(4, facing).at(32, 32) != kBlack));
    CHECK((drawOne(4, away).at(32, 32) == kBlack));
    CHECK((drawOne(4, mirrored).at(32, 32) != kBlack));
    // What is nearer hides the rest, in any order.
    const Image front = drawOne(4, facing);
    fixture.add(first + 4, glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, -1.0f)), 1);
    CHECK((fixture.draw().bytes == front.bytes));
    std::swap(fixture.view.instances[0], fixture.view.instances[1]);
    CHECK((fixture.draw().bytes == front.bytes));

    // Turned off with the pass "GBuffer", as the other views.
    fixture.settings.setPassEnabled(kay::render::GBufferPass::kName, false);
    const Image nothing = fixture.draw();
    CHECK(fixture.hasPass(kay::render::LightmapViewPass::kName));
    CHECK((nothing.at(32, 32) == kBlack));
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::GpuAssets: the uvs of the lightmaps, in both ways of loading")
{
    LightmapViewFixture fixture;
    kay::render::GpuAssets& assets = *fixture.assets;
    kay::assets::SceneAsset asset = assetOf(square(8, 4));
    asset.meshes.push_back(square(0, 0));
    const u32 whole = fixture.load(asset);
    fixture.add(whole);
    const Image expected = fixture.draw();
    checkSquares(expected, 8, 4);

    const kay::render::LoadingAsset loading = assets.beginAsset(asset);
    fixture.view.instances[0].mesh = loading.firstMesh;
    CHECK((fixture.draw().at(32, 32) == kBlack)); // not there yet
    const auto bytesOf = [](const kay::assets::SceneMesh& mesh)
    {
        return mesh.vertices.size() * sizeof(kay::assets::MeshVertex) + mesh.indices.size() * sizeof(u32);
    };
    const usize geometry = bytesOf(asset.meshes[0]) + bytesOf(asset.meshes[1]);
    for (u32 index = 0; index < asset.meshes.size(); ++index)
    {
        assets.addMesh(loading.id, index,
                       std::make_shared<const kay::assets::SceneMesh>(asset.meshes[index]));
    }
    CHECK(assets.loadingProgress().waitingBytes == geometry + asset.meshes[0].vertices.size() * 4);
    assets.waitForUploads();
    CHECK(assets.loadingProgress().ready == 2);
    CHECK((fixture.draw().bytes == expected.bytes));

    for (const u32 first : {whole, loading.firstMesh})
    {
        CAPTURE(first);
        const kay::render::GpuMesh& with = assets.mesh(first);
        CHECK(with.lightmapUvs.isValid());
        CHECK(with.lightmapWidth == 8);
        CHECK(with.lightmapHeight == 4);
        const kay::render::GpuMesh& without = assets.mesh(first + 1);
        CHECK(without.vertices.isValid());
        CHECK_FALSE(without.lightmapUvs.isValid());
        CHECK(without.lightmapWidth == 0);
        CHECK(without.lightmapHeight == 0);
    }

    // Destroyed while a mesh is on its way, the uvs go with the rest.
    const kay::render::LoadingAsset interrupted = assets.beginAsset(asset);
    assets.addMesh(interrupted.id, 0, std::make_shared<const kay::assets::SceneMesh>(asset.meshes[0]));
    assets.update();
    fixture.assets.reset();
    CHECK(fixture.device->validationMessageCount() == 0);
}
