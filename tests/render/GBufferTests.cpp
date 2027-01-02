// SPDX-License-Identifier: MIT
// The G-buffer on the GPU: GpuAssets loads meshes, materials and images, FrameGeometry lists what a
// RenderView draws, and GBufferPass draws it into the five targets, which the tests read back. Most scenes
// are a square from (-1, -1) to (1, 1) seen by a camera whose view and projection are the identity: world
// coordinates are clip coordinates, so the square fills the 16x16 targets at the depth of its z. The pass
// reads the camera from the constants of the frame (FrameConstantsBuffer). The shader is
// shaders/gbuffer.slang.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "rhi/PresentFixture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif
#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests folder (defined in tests/CMakeLists.txt)"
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
using kay::assets::AlphaMode;
using kay::assets::ColorSpace;
using kay::assets::Material;
using kay::assets::SceneAsset;
using kay::assets::SceneImage;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::render::FrameConstantsBuffer;
using kay::render::FrameGeometry;
using kay::render::GBufferPass;
using kay::render::GBufferPassParams;
using kay::render::GBufferTargets;
using kay::render::GpuAssets;
using kay::render::RenderGraph;
using kay::render::RenderInstance;
using kay::render::RenderView;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::TextureUsage;

constexpr u32 kSize = 16;
constexpr std::array<f32, 4> kBackground = {0.25f, 0.5f, 0.75f, 1.0f};

[[nodiscard]] std::optional<Device> createTestDevice()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// The device, the assets on it, what the frame needs and the pass, destroyed in the reverse order.
struct GBufferFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<FrameGeometry> geometry;
    std::optional<GBufferPass> pass;

    explicit GBufferFixture(std::optional<Device> created) : device(std::move(created))
    {
        REQUIRE(device.has_value());
        assets.emplace(*device);
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        geometry.emplace(*device);
        const std::optional<std::vector<std::byte>> shader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "gbuffer.spv");
        REQUIRE(shader.has_value());
        kay::render::GBufferPassDesc desc;
        desc.shader = *shader;
        pass = GBufferPass::create(*device, desc);
        REQUIRE(pass.has_value());
    }
};

struct SquareOptions
{
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f};
    bool clockwise = false; // seen from +Z, where the camera is
    f32 depth = 0.5f;
};

// A SceneAsset with one mesh, the square, drawn with `material`, which may use `images`.
[[nodiscard]] SceneAsset squareAsset(const Material& material, std::vector<SceneImage> images = {},
                                     const SquareOptions& options = {})
{
    SceneAsset asset;
    kay::assets::SceneMesh& mesh = asset.meshes.emplace_back();
    mesh.name = "test: square";
    constexpr std::array<std::array<f32, 4>, 4> kCorners = {{
        {-1.0f, -1.0f, 0.0f, 1.0f}, // x, y, u, v
        {1.0f, -1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f, 0.0f},
    }};
    for (const std::array<f32, 4>& corner : kCorners)
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = {corner[0], corner[1], options.depth};
        vertex.normal = {options.normal.x, options.normal.y, options.normal.z};
        vertex.uv = {corner[2], corner[3]};
        vertex.tangent = {options.tangent.x, options.tangent.y, options.tangent.z, options.tangent.w};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices =
        options.clockwise ? std::vector<u32>{0, 2, 1, 0, 3, 2} : std::vector<u32>{0, 1, 2, 0, 2, 3};
    kay::assets::MeshPart part;
    part.indexCount = 6;
    part.material = 0;
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
    asset.materials.push_back(material);
    asset.images = std::move(images);
    return asset;
}

// A 1x1 image of one RGBA8 color.
[[nodiscard]] SceneImage onePixel(std::array<u8, 4> color, ColorSpace colorSpace)
{
    kay::assets::ImageLoadOptions options;
    options.colorSpace = colorSpace;
    std::vector<std::byte> pixels = {std::byte{color[0]}, std::byte{color[1]}, std::byte{color[2]},
                                     std::byte{color[3]}};
    return SceneImage{"test: pixel",
                      kay::assets::imageFromPixels(1, 1, std::move(pixels), "test: pixel", options)};
}

// A view with the camera at the identity and one instance of mesh `mesh`.
[[nodiscard]] RenderView viewOf(u32 mesh, const Mat4& world = Mat4(1.0f))
{
    RenderView view;
    view.instances.push_back(RenderInstance{mesh, world});
    return view;
}

// The middle pixel of every target, decoded.
struct GBufferPixel
{
    std::array<u8, 4> albedo{};   // sRGB bytes
    std::array<f32, 2> normal{};  // octahedral, from -1 to 1
    std::array<u8, 4> material{}; // bytes
    std::array<f32, 4> hdr{};
    f32 depth = 0.0f;
};

// Draws `view` into new targets, in Device::submitImmediate, and reads their middle pixel back.
[[nodiscard]] GBufferPixel drawMiddlePixel(GBufferFixture& fixture, const RenderView& view,
                                           const GBufferPassParams& params = {})
{
    Device& device = *fixture.device;
    TexturePool pool(device);
    RenderGraph graph;
    const GBufferTargets targets =
        kay::render::createGBufferTargets(graph, {kSize, kSize}, TextureUsage::CopySource);
    const u64 frameConstants = fixture.frameConstants->write(view.camera, targets.size, 0);
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    fixture.pass->addPass(graph, targets, frameConstants, *fixture.geometry, *fixture.assets, params);
    bool executed = false;
    REQUIRE(device.submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
    REQUIRE(executed);

    const usize middle = usize{kSize / 2} * kSize + kSize / 2;
    const auto read = [&](kay::render::GraphTexture texture, usize bytesPerPixel)
    {
        const std::optional<std::vector<std::byte>> pixels = device.readTexture(graph.texture(texture), 0);
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == usize{kSize} * kSize * bytesPerPixel);
        std::vector<std::byte> pixel(bytesPerPixel);
        std::memcpy(pixel.data(), pixels->data() + middle * bytesPerPixel, bytesPerPixel);
        return pixel;
    };
    GBufferPixel result;
    std::memcpy(result.albedo.data(), read(targets.albedo, 4).data(), 4);
    std::memcpy(result.material.data(), read(targets.material, 4).data(), 4);
    std::array<i16, 2> normal{};
    std::memcpy(normal.data(), read(targets.normal, 4).data(), 4);
    for (usize i = 0; i < 2; ++i)
    {
        result.normal[i] = std::max(static_cast<f32>(normal[i]) / 32767.0f, -1.0f);
    }
    std::array<u16, 4> hdr{};
    std::memcpy(hdr.data(), read(targets.hdr, 8).data(), 8);
    for (usize i = 0; i < 4; ++i)
    {
        result.hdr[i] = kay::math::halfToFloat(hdr[i]);
    }
    std::memcpy(&result.depth, read(targets.depth, 4).data(), 4);
    return result;
}

void checkBytes(const std::array<u8, 4>& actual, const std::array<u8, 4>& expected)
{
    for (usize i = 0; i < 4; ++i)
    {
        CAPTURE(i);
        CHECK(std::abs(int{actual[i]} - int{expected[i]}) <= 1);
    }
}

void checkNormal(const std::array<f32, 2>& actual, f32 x, f32 y)
{
    CHECK(actual[0] == doctest::Approx(x).epsilon(0.01));
    CHECK(actual[1] == doctest::Approx(y).epsilon(0.01));
}

// Nothing drawn at the middle pixel: the targets keep their clear values.
void checkEmpty(const GBufferPixel& pixel)
{
    checkBytes(pixel.albedo, {0, 0, 0, 0});
    for (usize i = 0; i < 4; ++i)
    {
        CHECK(pixel.hdr[i] == doctest::Approx(kBackground[i]).epsilon(0.002));
    }
    CHECK(pixel.depth == 0.0f);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("render::GpuAssets: the meshes, materials and images of scenes, numbered in order")
{
    std::optional<SceneAsset> scene;
    {
        const kay::tests::ExpectedErrors expectedErrors; // the test scene warns on purpose
        scene = kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" /
                                      "scene.gltf");
    }
    REQUIRE(scene.has_value());
    std::optional<Device> device = createTestDevice();
    REQUIRE(device.has_value());
    {
        GpuAssets assets(*device);
        CHECK(assets.meshCount() == 0);
        CHECK(assets.materialCount() == 1); // glTF's default material
        CHECK_FALSE(assets.materialBuffer().isValid());

        CHECK(assets.addAsset(*scene) == 0u);
        CHECK(assets.meshCount() == 2);
        CHECK(assets.materialCount() == 3);
        CHECK(assets.textureCount() == 3);
        CHECK(assets.materialBuffer().isValid());
        // Panel: the quad with Painted (material 1) and the triangle with Plain (material 2).
        const kay::render::GpuMesh& panel = assets.mesh(0);
        CHECK(panel.vertices.isValid());
        CHECK(panel.indices.isValid());
        REQUIRE(panel.parts.size() == 2);
        CHECK(panel.parts[0].indexCount == 6);
        CHECK(panel.parts[0].material == 1);
        CHECK(panel.parts[1].firstIndex == 6);
        CHECK(panel.parts[1].material == 2);
        // With the boxes of the asset.
        CHECK((panel.bounds == scene->meshes[0].bounds));
        CHECK((panel.parts[0].bounds == scene->meshes[0].parts[0].bounds));
        CHECK((panel.parts[1].bounds == scene->meshes[0].parts[1].bounds));
        CHECK_FALSE(panel.parts[1].bounds.isEmpty());
        CHECK(assets.materialInfo(1).alphaMode == AlphaMode::Mask);
        CHECK(assets.materialInfo(1).doubleSided);
        CHECK(assets.materialInfo(2).alphaMode == AlphaMode::Opaque);

        // A second asset continues the numbering.
        CHECK(assets.addAsset(*scene) == 2u);
        CHECK(assets.meshCount() == 4);
        CHECK(assets.materialCount() == 5);
        CHECK(assets.textureCount() == 6);
        CHECK(assets.mesh(2).parts[0].material == 3);

        // A mesh without triangles gets no buffers.
        SceneAsset empty;
        empty.meshes.emplace_back().name = "test: empty";
        CHECK(assets.addAsset(empty) == 4u);
        CHECK_FALSE(assets.mesh(4).vertices.isValid());
        CHECK(assets.mesh(4).parts.empty());
        device->flushUploads();
    }
    device->waitIdle();
    // Destroyed with the GpuAssets.
    const kay::rhi::MemoryStats memory = device->memoryStats();
    CHECK(memory.liveBuffers == 0u);
    CHECK(memory.liveTextures == 0u);
    checkNoMessages(*device);
}

TEST_CASE("render::GpuAssets: an image and the materials of an asset that is there change")
{
    GBufferFixture fixture(createTestDevice());
    Device& device = *fixture.device;
    GpuAssets& assets = *fixture.assets;
    Material material;
    material.baseColorTexture = 0;
    const SceneAsset asset = squareAsset(material, {onePixel({255, 0, 0, 255}, ColorSpace::Srgb)});
    // One of another size: 4x4 pixels of one color.
    const auto larger = [](std::array<u8, 4> color)
    {
        std::vector<std::byte> pixels;
        for (u32 i = 0; i < 16; ++i)
        {
            for (const u8 value : color)
            {
                pixels.push_back(std::byte{value});
            }
        }
        SceneImage image;
        image.name = "larger";
        image.image = kay::assets::imageFromPixels(4, 4, std::move(pixels), "test: larger");
        return std::make_shared<const SceneImage>(std::move(image));
    };
    const auto update = [&]
    {
        for (u32 i = 0; i < 100000 && !assets.loadingProgress().isDone(); ++i)
        {
            device.updateUploads();
            assets.update();
        }
        REQUIRE(assets.loadingProgress().isDone());
    };
    GBufferPassParams params;
    params.background = kBackground;

    // Another asset before it: the numbers are not all 0.
    REQUIRE(assets.addAsset(squareAsset(Material{})) == 0u);
    u32 mesh = 0;
    SUBCASE("one that came whole")
    {
        const std::optional<u32> whole = assets.addAsset(asset);
        REQUIRE(whole.has_value());
        mesh = *whole;
        CHECK(assets.loadingProgress().total == 0);
    }
    SUBCASE("one that came a piece at a time")
    {
        const kay::render::LoadingAsset loading = assets.beginAsset(asset);
        mesh = loading.firstMesh;
        assets.addMesh(loading.id, 0, std::make_shared<const kay::assets::SceneMesh>(asset.meshes[0]));
        assets.addImage(loading.id, 0, std::make_shared<const SceneImage>(asset.images[0]));
        update();
        CHECK(assets.assetOf(mesh) == loading.id);
    }
    const u32 id = assets.assetOf(mesh);
    CHECK(id != assets.assetOf(0));
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {255, 0, 0, 255});
    const u32 total = std::max(assets.loadingProgress().total, 1u);
    const kay::rhi::BufferHandle table = assets.materialBuffer();

    // The old image is drawn until the new one is there, and the materials notice nothing.
    assets.addImage(id, 0, larger({0, 255, 0, 255}));
    CHECK_FALSE(assets.loadingProgress().isDone());
    CHECK(assets.loadingProgress().total == total);
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {255, 0, 0, 255});
    update();
    CHECK(assets.loadingProgress().ready == total);
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {0, 255, 0, 255});
    CHECK_FALSE((assets.materialBuffer() == table)); // with the new texture
    CHECK(assets.textureCount() == 1);
    const u64 textures = device.memoryStats().liveTextures;

    // The last one wins, and one that cannot be read leaves what was there.
    assets.addImage(id, 0, larger({255, 255, 0, 255}));
    assets.addImage(id, 0, larger({0, 0, 255, 255}));
    assets.addImage(id, 0, nullptr);
    update();
    CHECK(assets.loadingProgress().total == total);
    CHECK(assets.loadingProgress().ready == total);
    CHECK(assets.loadingProgress().failed == 0);
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {0, 0, 255, 255});
    CHECK(device.memoryStats().liveTextures == textures);

    // Other materials in the same places.
    std::vector<Material> materials = {material};
    materials[0].baseColorTexture = kay::assets::kNoIndex;
    materials[0].baseColorFactor = {1.0f, 0.0f, 0.0f, 1.0f};
    materials[0].doubleSided = true;
    const u32 number = assets.mesh(mesh).parts[0].material;
    CHECK_FALSE(assets.materialInfo(number).doubleSided);
    assets.setMaterials(id, materials);
    assets.waitForUploads();
    CHECK(assets.materialInfo(number).doubleSided);
    CHECK_FALSE((assets.materialBuffer() == table));
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {255, 0, 0, 255});
    // With the texture that is there by now.
    materials[0] = material;
    assets.setMaterials(id, materials);
    assets.waitForUploads();
    checkBytes(drawMiddlePixel(fixture, viewOf(mesh), params).albedo, {0, 0, 255, 255});
    checkBytes(drawMiddlePixel(fixture, viewOf(0), params).albedo, {255, 255, 255, 255});
    checkNoMessages(device);
}

TEST_CASE("render::GpuAssets: an asset that arrives a piece at a time")
{
    GBufferFixture fixture(createTestDevice());
    Device& device = *fixture.device;
    GpuAssets& assets = *fixture.assets;
    // White, with a red texture; it emits the light of a green one.
    Material material;
    material.baseColorTexture = 0;
    material.emissiveTexture = 1;
    material.emissiveFactor = {0.5f, 0.5f, 0.5f};
    const SceneAsset asset = squareAsset(material, {onePixel({255, 0, 0, 255}, ColorSpace::Srgb),
                                                    onePixel({0, 255, 0, 255}, ColorSpace::Srgb)});
    // The program that reads the files knows the lists, and nothing else.
    SceneAsset lists;
    lists.meshes.emplace_back().name = asset.meshes[0].name;
    lists.materials = asset.materials;
    lists.images.resize(asset.images.size());
    const auto mesh = std::make_shared<const kay::assets::SceneMesh>(asset.meshes[0]);
    const auto image = [&asset](usize index)
    {
        return std::make_shared<const SceneImage>(asset.images[index]);
    };
    // What a frame does, until everything that was given is in use.
    const auto updateUntil = [&](u32 ready)
    {
        for (u32 i = 0; i < 100000 && assets.loadingProgress().ready < ready; ++i)
        {
            device.updateUploads();
            assets.update();
        }
        // No more than this: a program stops here, when the last piece is ready.
        REQUIRE(assets.loadingProgress().ready == ready);
    };
    GBufferPassParams params;
    params.background = kBackground;
    // The dark color that stands for the texture: a fifth of the white factor, encoded to sRGB.
    const std::array<u8, 4> standIn = {124, 124, 124, 255};

    const kay::render::LoadingAsset loading = assets.beginAsset(lists);
    CHECK(assets.meshCount() == 1);
    CHECK(assets.materialCount() == 2);
    CHECK(assets.textureCount() == 0);
    CHECK(assets.loadingProgress().total == 3);
    CHECK_FALSE(assets.loadingProgress().isDone());

    SUBCASE("each piece changes the image when it is there")
    {
        checkEmpty(drawMiddlePixel(fixture, viewOf(loading.firstMesh), params));
        CHECK(fixture.geometry->skippedInstances() == 0); // a mesh that is not there yet is no mistake

        assets.addMesh(loading.id, 0, mesh);
        CHECK(assets.loadingProgress().waitingBytes > 0);
        updateUntil(1);
        CHECK(assets.loadingProgress().waitingBytes == 0);
        CHECK(mesh.use_count() == 1); // nobody keeps the memory of what is on the GPU
        GBufferPixel pixel = drawMiddlePixel(fixture, viewOf(loading.firstMesh), params);
        checkBytes(pixel.albedo, standIn);
        CHECK(pixel.hdr[1] == 0.0f);

        // In any order.
        assets.addImage(loading.id, 1, image(1));
        updateUntil(2);
        pixel = drawMiddlePixel(fixture, viewOf(loading.firstMesh), params);
        checkBytes(pixel.albedo, standIn);
        CHECK(pixel.hdr[0] == 0.0f);
        CHECK(pixel.hdr[1] == doctest::Approx(0.5f).epsilon(0.002));

        assets.addImage(loading.id, 0, image(0));
        updateUntil(3);
        CHECK(assets.loadingProgress().isDone());
        CHECK(assets.textureCount() == 2);
        pixel = drawMiddlePixel(fixture, viewOf(loading.firstMesh), params);
        checkBytes(pixel.albedo, {255, 0, 0, 255});

        // The same as the asset that comes whole.
        const std::optional<u32> whole = assets.addAsset(asset);
        REQUIRE(whole.has_value());
        const GBufferPixel expected = drawMiddlePixel(fixture, viewOf(*whole), params);
        CHECK((pixel.albedo == expected.albedo));
        CHECK((pixel.normal == expected.normal));
        CHECK((pixel.material == expected.material));
        CHECK((pixel.hdr == expected.hdr));
        CHECK(pixel.depth == expected.depth);
    }
    SUBCASE("what cannot be read does not stop the rest")
    {
        assets.addImage(loading.id, 0, nullptr);
        assets.addMesh(loading.id, 0, mesh);
        assets.addImage(loading.id, 1, image(1));
        assets.waitForUploads();
        CHECK(assets.loadingProgress().ready == 2);
        CHECK(assets.loadingProgress().failed == 1);
        CHECK(assets.loadingProgress().isDone());
        const GBufferPixel pixel = drawMiddlePixel(fixture, viewOf(loading.firstMesh), params);
        checkBytes(pixel.albedo, standIn);
        CHECK(pixel.hdr[1] == doctest::Approx(0.5f).epsilon(0.002));
    }
    SUBCASE("two assets at once, one of them whole")
    {
        const kay::render::LoadingAsset second = assets.beginAsset(lists);
        CHECK(second.firstMesh == 1);
        assets.addMesh(second.id, 0, mesh);
        device.updateUploads();
        assets.update();
        const std::optional<u32> whole = assets.addAsset(asset);
        CHECK(whole == 2u);
        assets.addImage(second.id, 0, image(0));
        assets.addImage(second.id, 1, image(1));
        assets.waitForUploads();
        checkEmpty(drawMiddlePixel(fixture, viewOf(loading.firstMesh), params));
        for (const u32 number : {second.firstMesh, *whole})
        {
            CAPTURE(number);
            checkBytes(drawMiddlePixel(fixture, viewOf(number), params).albedo, {255, 0, 0, 255});
        }
    }
    SUBCASE("the assets go while they load")
    {
        assets.addMesh(loading.id, 0, mesh);
        assets.addImage(loading.id, 0, image(0));
        device.updateUploads();
        assets.update();
        assets.addImage(loading.id, 1, image(1));
        fixture.assets.reset();
        device.waitForUploads();
        CHECK(device.memoryStats().liveTextures == 0u);
        CHECK(mesh.use_count() == 1);
    }
    checkNoMessages(device);
}

TEST_CASE("render::GBufferPass: a square fills the G-buffer with its material")
{
    GBufferFixture fixture(createTestDevice());
    Material material;
    material.baseColorFactor = {0.5f, 0.25f, 1.0f, 1.0f};
    material.metallicFactor = 0.25f;
    material.roughnessFactor = 0.75f;
    material.emissiveFactor = {0.1f, 0.2f, 0.3f};
    material.emissiveStrength = 2.0f;
    const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material));
    REQUIRE(mesh.has_value());

    GBufferPassParams params;
    params.background = kBackground;
    const GBufferPixel pixel = drawMiddlePixel(fixture, viewOf(*mesh), params);
    CHECK(fixture.pass->drawCount() == 1);
    CHECK(fixture.pass->culledCount() == 0);
    CHECK(fixture.geometry->skippedInstances() == 0);
    // Albedo: the linear base color, encoded to sRGB by the target; occlusion 1 in alpha.
    checkBytes(pixel.albedo, {188, 137, 255, 255});
    // The normal faces the camera, +Z: the middle of the octahedron.
    checkNormal(pixel.normal, 0.0f, 0.0f);
    // Roughness, metallic, shading model 0.
    checkBytes(pixel.material, {191, 64, 0, 0});
    // The emitted light alone, factor times strength: the pass "Lighting" adds the reflected light.
    CHECK(pixel.hdr[0] == doctest::Approx(0.2f).epsilon(0.002));
    CHECK(pixel.hdr[1] == doctest::Approx(0.4f).epsilon(0.002));
    CHECK(pixel.hdr[2] == doctest::Approx(0.6f).epsilon(0.002));
    CHECK(pixel.hdr[3] == doctest::Approx(1.0f));
    CHECK(pixel.depth == doctest::Approx(0.5f));

    SUBCASE("turned off, the pass only clears")
    {
        params.drawInstances = false;
        checkEmpty(drawMiddlePixel(fixture, viewOf(*mesh), params));
        CHECK(fixture.pass->drawCount() == 0);
    }
    SUBCASE("an instance of a mesh that is not on the GPU is skipped")
    {
        checkEmpty(drawMiddlePixel(fixture, viewOf(*mesh + 1), params));
        CHECK(fixture.geometry->skippedInstances() == 1);
        CHECK(fixture.pass->drawCount() == 0);
    }
    SUBCASE("the emitted light and the background stop at half of the largest half float")
    {
        // The other half is for the reflected light, which the pass "Lighting" adds: the sum is never
        // infinite.
        params.emissiveScale = 1e6f;
        params.background = {1e6f, 32752.0f, 0.5f, 1.0f};
        const GBufferPixel bright = drawMiddlePixel(fixture, viewOf(*mesh), params);
        params.drawInstances = false;
        const GBufferPixel background = drawMiddlePixel(fixture, viewOf(*mesh), params);
        for (usize channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            CHECK(bright.hdr[channel] == 32752.0f);
        }
        CHECK((background.hdr == std::array<f32, 4>{32752.0f, 32752.0f, 0.5f, 1.0f}));
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferPass: textures, normal maps and instance transforms")
{
    GBufferFixture fixture(createTestDevice());
    Material material;
    material.metallicFactor = 0.0f;

    SUBCASE("the base color texture, sRGB, times the factor")
    {
        material.baseColorTexture = 0;
        const std::optional<u32> mesh = fixture.assets->addAsset(
            squareAsset(material, {onePixel({200, 100, 50, 255}, ColorSpace::Srgb)}));
        REQUIRE(mesh.has_value());
        checkBytes(drawMiddlePixel(fixture, viewOf(*mesh)).albedo, {200, 100, 50, 255});
    }
    SUBCASE("a normal map turns the normal along the tangent")
    {
        // (1, 0, 0) in tangent space: the normal becomes the tangent, +X.
        material.normalTexture = 0;
        const std::optional<u32> mesh = fixture.assets->addAsset(
            squareAsset(material, {onePixel({255, 128, 128, 255}, ColorSpace::Linear)}));
        REQUIRE(mesh.has_value());
        checkNormal(drawMiddlePixel(fixture, viewOf(*mesh)).normal, 1.0f, 0.0f);
    }
    SUBCASE("a normal map of the cooker has x and y alone, and z follows from them")
    {
        // (0.6, 0, 0.8) as one BC5 block: two values for each channel, the same, and every pixel takes the
        // first. Octahedral, x is 0.6 / (0.6 + 0.8).
        SceneImage image;
        image.name = "test: BC5";
        image.image.width = 1;
        image.image.height = 1;
        image.image.format = kay::assets::PixelFormat::Bc5;
        image.image.colorSpace = ColorSpace::Linear;
        image.image.levels = kay::assets::imageLevels(image.image.format, 1, 1, 1);
        image.image.pixels.resize(16);
        image.image.pixels[0] = image.image.pixels[1] = std::byte{204};
        image.image.pixels[8] = image.image.pixels[9] = std::byte{128};
        material.normalTexture = 0;
        const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material, {image}));
        REQUIRE(mesh.has_value());
        checkNormal(drawMiddlePixel(fixture, viewOf(*mesh)).normal, 0.6f / 1.4f, 0.0f);
        // The scale makes x and y smaller, and leaves z: (0.3, 0, 0.8), then normalized.
        material.normalScale = 0.5f;
        const std::optional<u32> flatter = fixture.assets->addAsset(squareAsset(material, {image}));
        REQUIRE(flatter.has_value());
        checkNormal(drawMiddlePixel(fixture, viewOf(*flatter)).normal, 0.3f / 1.1f, 0.0f);
    }
    SUBCASE("without tangents the normal map is not used")
    {
        material.normalTexture = 0;
        SquareOptions options;
        options.tangent = Vec4(0.0f);
        const std::optional<u32> mesh = fixture.assets->addAsset(
            squareAsset(material, {onePixel({255, 128, 128, 255}, ColorSpace::Linear)}, options));
        REQUIRE(mesh.has_value());
        checkNormal(drawMiddlePixel(fixture, viewOf(*mesh)).normal, 0.0f, 0.0f);
    }
    SUBCASE("the normal turns with the instance")
    {
        // A normal along +Y, turned 90 degrees around Z: -X. The square still fills the target.
        SquareOptions options;
        options.normal = Vec3(0.0f, 1.0f, 0.0f);
        const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material, {}, options));
        REQUIRE(mesh.has_value());
        const Mat4 turn = glm::rotate(Mat4(1.0f), kay::math::radians(90.0f), Vec3(0.0f, 0.0f, 1.0f));
        checkNormal(drawMiddlePixel(fixture, viewOf(*mesh, turn)).normal, -1.0f, 0.0f);
    }
    SUBCASE("a mirrored instance is drawn, and its normal map keeps the right orientation")
    {
        // (0, 1, 0) in tangent space points to the top of the image: +Y in the world, mirrored or not.
        material.normalTexture = 0;
        const std::optional<u32> mesh = fixture.assets->addAsset(
            squareAsset(material, {onePixel({128, 255, 128, 255}, ColorSpace::Linear)}));
        REQUIRE(mesh.has_value());
        const Mat4 mirror = glm::scale(Mat4(1.0f), Vec3(-1.0f, 1.0f, 1.0f));
        const GBufferPixel pixel = drawMiddlePixel(fixture, viewOf(*mesh, mirror));
        CHECK(fixture.pass->drawCount() == 1);
        checkBytes({pixel.albedo[3], 0, 0, 0}, {255, 0, 0, 0}); // drawn: occlusion 1 in alpha
        checkNormal(pixel.normal, 0.0f, 1.0f);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferPass: back faces, double-sided materials and alpha masks")
{
    GBufferFixture fixture(createTestDevice());
    GBufferPassParams params;
    params.background = kBackground;
    Material material;

    SUBCASE("a back face is culled")
    {
        SquareOptions options;
        options.clockwise = true;
        const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material, {}, options));
        REQUIRE(mesh.has_value());
        checkEmpty(drawMiddlePixel(fixture, viewOf(*mesh), params));
    }
    SUBCASE("a double-sided material shows the back face, with the normal turned to it")
    {
        // The square faces away from the camera, and so does its normal (-Z): seen from behind it becomes +Z.
        material.doubleSided = true;
        SquareOptions options;
        options.clockwise = true;
        options.normal = Vec3(0.0f, 0.0f, -1.0f);
        const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material, {}, options));
        REQUIRE(mesh.has_value());
        const GBufferPixel pixel = drawMiddlePixel(fixture, viewOf(*mesh), params);
        checkBytes(pixel.albedo, {255, 255, 255, 255});
        checkNormal(pixel.normal, 0.0f, 0.0f);
    }
    SUBCASE("an alpha mask discards below the cutoff")
    {
        material.alphaMode = AlphaMode::Mask;
        material.alphaCutoff = 0.5f;
        material.baseColorFactor = {1.0f, 1.0f, 1.0f, 0.25f};
        const std::optional<u32> transparent = fixture.assets->addAsset(squareAsset(material));
        material.baseColorFactor = {1.0f, 1.0f, 1.0f, 0.75f};
        const std::optional<u32> solid = fixture.assets->addAsset(squareAsset(material));
        REQUIRE(transparent.has_value());
        REQUIRE(solid.has_value());
        checkEmpty(drawMiddlePixel(fixture, viewOf(*transparent), params));
        checkBytes(drawMiddlePixel(fixture, viewOf(*solid), params).albedo, {255, 255, 255, 255});
    }
    SUBCASE("a transparent material is for the pass Transparent")
    {
        material.alphaMode = AlphaMode::Blend;
        material.baseColorFactor = {1.0f, 1.0f, 1.0f, 0.75f};
        const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(material));
        REQUIRE(mesh.has_value());
        CHECK((fixture.assets->materialInfo(1).alphaMode == AlphaMode::Blend));
        checkEmpty(drawMiddlePixel(fixture, viewOf(*mesh), params));
        CHECK(fixture.pass->drawCount() == 0);
        CHECK(fixture.pass->culledCount() == 0);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferPass: the parts that the frustum does not see are not drawn")
{
    GBufferFixture fixture(createTestDevice());
    const std::optional<u32> mesh = fixture.assets->addAsset(squareAsset(Material{}));
    REQUIRE(mesh.has_value());
    // The camera of the identity sees x from -1 to 1: the square where it is, one that fills half of the
    // image, and one beyond its right edge.
    RenderView view = viewOf(*mesh);
    view.instances.push_back(RenderInstance{*mesh, glm::translate(Mat4(1.0f), Vec3(1.0f, 0.0f, 0.0f))});
    view.instances.push_back(RenderInstance{*mesh, glm::translate(Mat4(1.0f), Vec3(2.5f, 0.0f, 0.0f))});

    GBufferPassParams params;
    params.frustum = kay::math::Frustum::fromViewProjection(view.camera.projection * view.camera.view);
    checkBytes(drawMiddlePixel(fixture, view, params).albedo, {255, 255, 255, 255});
    CHECK(fixture.pass->drawCount() == 2);
    CHECK(fixture.pass->culledCount() == 1);

    SUBCASE("without a frustum they all are")
    {
        params.frustum.reset();
        checkBytes(drawMiddlePixel(fixture, view, params).albedo, {255, 255, 255, 255});
        CHECK(fixture.pass->drawCount() == 3);
        CHECK(fixture.pass->culledCount() == 0);
    }
    SUBCASE("with nothing in view the pass only clears")
    {
        params.background = kBackground;
        view.instances.erase(view.instances.begin(), view.instances.begin() + 2);
        checkEmpty(drawMiddlePixel(fixture, view, params));
        CHECK(fixture.pass->drawCount() == 0);
        CHECK(fixture.pass->culledCount() == 1);
    }
    SUBCASE("turned off, the pass neither draws nor discards")
    {
        params.drawInstances = false;
        static_cast<void>(drawMiddlePixel(fixture, view, params));
        CHECK(fixture.pass->drawCount() == 0);
        CHECK(fixture.pass->culledCount() == 0);
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::GBufferPass: in frames, with the instance buffer growing")
{
    kay::tests::PresentFixture present;
    REQUIRE(present.create(/*vsync=*/false));
    Device& device = *present.device;
    std::optional<GpuAssets> assets;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<FrameGeometry> geometry;
    std::optional<GBufferPass> pass;
    assets.emplace(device);
    geometry.emplace(device);
    frameConstants = FrameConstantsBuffer::create(device);
    REQUIRE(frameConstants.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "gbuffer.spv");
    REQUIRE(shader.has_value());
    kay::render::GBufferPassDesc desc;
    desc.shader = *shader;
    pass = GBufferPass::create(device, desc);
    REQUIRE(pass.has_value());
    const std::optional<u32> mesh = assets->addAsset(squareAsset(Material{}));
    REQUIRE(mesh.has_value());

    TexturePool pool(device);
    RenderGraph graph;
    RenderView view;
    u32 drawn = 0;
    for (u32 attempt = 0; attempt < 100 && drawn < 6; ++attempt)
    {
        if (!present.beginFrame())
        {
            continue;
        }
        // 1, 41, 81... instances: the buffer of the frame grows past its first size while frames are in
        // flight.
        view.instances.assign(drawn * 40 + 1, RenderInstance{*mesh, Mat4(1.0f)});
        graph.clear();
        const GBufferTargets targets = kay::render::createGBufferTargets(graph, {kSize, kSize});
        const u64 constants = frameConstants->write(view.camera, targets.size, drawn);
        REQUIRE(geometry->update(view, *assets));
        pass->addPass(graph, targets, constants, *geometry, *assets, GBufferPassParams{});
        CHECK(pass->drawCount() == view.instances.size());
        device.clearBackbuffer(0.0f, 0.0f, 0.0f);
        CommandList commands = device.commandList();
        REQUIRE(graph.execute(pool, commands));
        device.endFrame();
        ++drawn;
    }
    CHECK(drawn == 6);
    device.waitIdle();
    checkNoMessages(device);
}
