// SPDX-License-Identifier: MIT
// game::TextureStreamer: the textures of a scene, from their cooked files to the GPU, a few levels at a time.
// The files are made here, with the writer of kay-cook; each level of an image has a color of its own, so
// that what is on the GPU says which it is.
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/SceneView.h"
#include "kay/game/TextureStreamer.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/io/FileSystem.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u64;
using kay::u8;
using kay::assets::CookedKind;
using kay::assets::CookedScene;
using kay::assets::SceneMesh;
using kay::game::TextureStreamer;
using kay::render::GpuAssets;
using kay::render::LoadingAsset;
using kay::render::RenderSettings;
using kay::tests::ExpectedErrors;

constexpr std::string_view kFolder = "content:/cooked";
constexpr u32 kSide = 1024;
constexpr u32 kTail = 3; // the level of 128 x 128
constexpr u32 kHeight = 720;

// The red of a level; the green is that of the whole image.
[[nodiscard]] u8 colorOf(u32 level)
{
    return static_cast<u8>(10 + 20 * level);
}

[[nodiscard]] std::vector<std::byte> imageFile(u32 side, u8 green)
{
    kay::assets::Image image;
    image.width = side;
    image.height = side;
    image.format = kay::assets::PixelFormat::Rgba8;
    image.colorSpace = kay::assets::ColorSpace::Linear;
    image.levels = kay::assets::imageLevels(image.format, side, side, kay::assets::mipLevelCount(side, side));
    for (u32 level = 0; level < image.levels.size(); ++level)
    {
        const std::array<std::byte, 4> pixel = {std::byte{colorOf(level)}, std::byte{green}, std::byte{0},
                                                std::byte{255}};
        for (u64 i = 0; i < image.levels[level].size; i += pixel.size())
        {
            image.pixels.insert(image.pixels.end(), pixel.begin(), pixel.end());
        }
    }
    std::optional<std::vector<std::byte>> file = kay::import::writeKtx2(image, kay::hash128(image.pixels));
    REQUIRE(file.has_value());
    return std::move(*file);
}

// A square of two meters around the origin, facing +Z, with its image once over it.
[[nodiscard]] SceneMesh square(u32 material)
{
    SceneMesh mesh;
    mesh.name = "square";
    for (const auto& [x, y] : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}})
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = {x, y, 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        vertex.uv = {x * 0.5f + 0.5f, 0.5f - y * 0.5f};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    kay::assets::MeshPart part;
    part.indexCount = 6;
    part.material = material;
    part.uvDensity = 0.5f;
    mesh.parts.push_back(part);
    kay::assets::computeBounds(mesh);
    return mesh;
}

// Two squares, one at the origin and the other ten meters to its right, each with an image; and the files.
struct StreamFixture
{
    kay::tests::ScratchDirectory scratch{"kay-texture-streamer"};
    kay::io::FileSystem files;
    std::optional<kay::JobSystem> jobs;
    std::optional<kay::rhi::Device> device;
    std::optional<GpuAssets> gpu;
    std::optional<TextureStreamer> textures;
    CookedScene cooked;
    LoadingAsset loading;
    kay::scene::Scene scene;
    RenderSettings settings;

    // The images before `firstFile` have no file.
    explicit StreamFixture(u32 firstFile = 0)
    {
        REQUIRE(files.mount("content", scratch.path()));
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 2;
        jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());
        kay::render::GpuAssetsDesc assetsDesc;
        assetsDesc.extraUsage = kay::rhi::TextureUsage::CopySource; // levelOnGpu
        gpu.emplace(*device, assetsDesc);

        for (u32 i = 0; i < 2; ++i)
        {
            cooked.images.push_back(kay::Guid{1, i + 1});
            cooked.asset.images.emplace_back().name = "image " + std::to_string(i);
            kay::assets::Material& material = cooked.asset.materials.emplace_back();
            material.baseColorTexture = i;
            material.occlusionTexture = i;
            cooked.meshes.push_back(kay::Guid{2, i + 1});
            cooked.asset.meshes.push_back(square(i));
            kay::assets::Node& node = cooked.asset.nodes.emplace_back();
            node.mesh = i;
            for (const u32 diagonal : {0u, 5u, 10u, 15u})
            {
                node.localTransform[diagonal] = 1.0f;
            }
            node.localTransform[12] = 10.0f * static_cast<f32>(i);
            node.worldTransform = node.localTransform;
            if (i >= firstFile)
            {
                writeImage(i, kSide, static_cast<u8>(100 + i));
            }
        }
        textures.emplace(*device, files, *jobs, *gpu);
        loading = gpu->beginAsset(cooked.asset);
        for (u32 i = 0; i < 2; ++i)
        {
            gpu->addMesh(loading.id, i, std::make_shared<const SceneMesh>(cooked.asset.meshes[i]));
        }
        textures->addScene(kFolder, cooked, loading);
        static_cast<void>(scene.addAsset(cooked.asset, {{}, loading.firstMesh}));
        scene.camera().position = {0.0f, 0.0f, 3.0f};
        scene.updateTransforms();
    }

    void writeImage(u32 index, u32 side, u8 green) const
    {
        const std::filesystem::path path =
            scratch.path() / "cooked" / kay::assets::cookedFileName(cooked.images[index], CookedKind::Image);
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        REQUIRE(kay::writeBinaryFile(path, imageFile(side, green)));
    }

    // One iteration of the loop of a program.
    void frame()
    {
        device->updateUploads(); // beginFrame, on a device with a window
        gpu->update();
        textures->update();
        kay::render::RenderView view;
        static_cast<void>(kay::game::fillRenderView(scene, 1.0f, view));
        textures->follow(scene, view.camera, kHeight, settings);
    }
    // Frames until nothing changes any more, and for `seconds` at least.
    void settle(f64 seconds = 0.0)
    {
        const kay::Stopwatch stopwatch;
        do
        {
            frame();
            if (stopwatch.elapsedSeconds() > 30.0)
            {
                FAIL("the textures never settle");
            }
        } while (!textures->isSettled() || stopwatch.elapsedSeconds() < seconds);
    }

    // The level of the file that is the largest on the GPU, read from there.
    [[nodiscard]] u32 levelOnGpu(u32 image, u8 green)
    {
        const auto pixels = device->readTexture(gpu->imageTexture(loading.id, image), 0);
        REQUIRE(pixels.has_value());
        CHECK(std::to_integer<u32>((*pixels)[1]) == green);
        const u32 level = (std::to_integer<u32>((*pixels)[0]) - 10) / 20;
        CHECK(level == textures->residentLevel(loading.id, image));
        return level;
    }
};

} // namespace

TEST_CASE("game::TextureStreamer: the small levels first, then those that the image needs")
{
    StreamFixture fixture;
    CHECK_FALSE(fixture.textures->isSettled());
    CHECK_FALSE(fixture.textures->residentLevel(fixture.loading.id, 0).has_value());
    // The loading is over with the small levels alone: nobody has looked at the scene yet.
    while (!fixture.gpu->loadingProgress().isDone())
    {
        fixture.device->updateUploads();
        fixture.gpu->update();
        fixture.textures->update();
    }
    fixture.textures->update();
    CHECK(fixture.gpu->loadingProgress().failed == 0);
    CHECK(fixture.levelOnGpu(0, 100) == kTail);
    CHECK(fixture.levelOnGpu(1, 101) == kTail);
    CHECK(fixture.gpu->textureCount() == 2);

    // From three meters the first square is 2 * 720 / (2 * tan(30°)) / 3 = 416 pixels wide: the level of 512.
    // The second is out of sight, ten meters away: as if it were at the corner of the image.
    fixture.settle();
    CHECK(fixture.levelOnGpu(0, 100) == 1);
    CHECK(fixture.levelOnGpu(1, 101) == 2);
    const u64 settled = fixture.textures->stats().residentBytes;
    CHECK(fixture.textures->stats().blurred == 0);
    CHECK(fixture.gpu->loadingProgress().total == 4); // nothing of this counts

    // Nearer, all of it.
    fixture.scene.camera().position.z = 1.0f;
    fixture.settle(0.2);
    CHECK(fixture.levelOnGpu(0, 100) == 0);
    CHECK(fixture.textures->stats().residentBytes > settled);
    CHECK(fixture.device->memoryStats().liveTextures == 2);

    // Far away again it stays, because there is room; with a small budget what stays is what fits in it,
    // here the level of 256 of both.
    fixture.scene.camera().position.z = 30.0f;
    fixture.settle(TextureStreamer::kSecondsBetweenPlans * 2.0);
    CHECK(fixture.levelOnGpu(0, 100) == 0);
    fixture.settings.textureBudgetMiB = 1;
    fixture.settle(kay::render::TextureResidency::kHoldSeconds + 0.5);
    CHECK(fixture.levelOnGpu(0, 100) == 2);
    CHECK(fixture.levelOnGpu(1, 101) == 2);
    CHECK(fixture.textures->stats().residentBytes <= 1024 * 1024);

    // Without the streaming every texture is whole, as far as textureMaxSize lets it.
    fixture.settings.textureStreaming = false;
    fixture.settings.textureMaxSize = 512;
    fixture.settle(0.2);
    CHECK(fixture.levelOnGpu(0, 100) == 1);
    CHECK(fixture.levelOnGpu(1, 101) == 1);
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("game::TextureStreamer: an image whose file changes, and materials that change")
{
    StreamFixture fixture;
    fixture.scene.camera().position.z = 1.0f;
    fixture.settle(0.2);
    REQUIRE(fixture.levelOnGpu(0, 100) == 0);

    fixture.writeImage(0, 256, 200);
    u32 done = 0;
    REQUIRE(fixture.textures->reloadImage(fixture.loading.id, 0,
                                          [&done](bool succeeded) { done += succeeded ? 1 : 100; }));
    CHECK_FALSE(fixture.textures->isSettled());
    fixture.settle(0.2);
    CHECK(done == 1);
    CHECK(fixture.levelOnGpu(0, 200) == 0); // of 256 pixels now
    CHECK_FALSE(fixture.textures->reloadImage(fixture.loading.id + 1, 0, [](bool) { FAIL("not theirs"); }));

    // The file has become another and nobody has said it: what cannot be read leaves what there is.
    {
        const ExpectedErrors expectedErrors;
        fixture.scene.camera().position = {10.0f, 0.0f, 30.0f};
        fixture.writeImage(1, 512, 201);
        fixture.settings.textureStreaming = false; // asks for the whole of it
        fixture.settle(0.2);
        CHECK(fixture.levelOnGpu(1, 101) == 2);
        fixture.settings.textureStreaming = true;
        done = 0;
        REQUIRE(fixture.textures->reloadImage(fixture.loading.id, 1,
                                              [&done](bool succeeded) { done += succeeded ? 1 : 100; }));
        fixture.scene.camera().position = {10.0f, 0.0f, 1.0f};
        fixture.settle(0.2);
        CHECK(done == 1);
        CHECK(fixture.levelOnGpu(1, 201) == 0);
    }

    // The second square has the first image too: nobody needs the second one any more.
    std::vector<kay::assets::Material> materials = fixture.cooked.asset.materials;
    materials[1] = materials[0];
    fixture.gpu->setMaterials(fixture.loading.id, materials);
    fixture.textures->setMaterials(fixture.loading.id, materials);
    fixture.settings.textureBudgetMiB = 1;
    fixture.settle(kay::render::TextureResidency::kHoldSeconds + 0.5);
    CHECK(fixture.levelOnGpu(0, 200) == 0);
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("game::TextureStreamer: images that cannot be read")
{
    StreamFixture fixture(1);
    {
        const ExpectedErrors expectedErrors;
        fixture.settle(0.2);
    }
    CHECK(fixture.gpu->loadingProgress().isDone());
    CHECK(fixture.gpu->loadingProgress().failed == 1);
    CHECK_FALSE(fixture.textures->residentLevel(fixture.loading.id, 0).has_value());
    CHECK(fixture.levelOnGpu(1, 101) == 2);

    // It can come later.
    fixture.writeImage(0, kSide, 100);
    bool succeeded = false;
    REQUIRE(
        fixture.textures->reloadImage(fixture.loading.id, 0, [&succeeded](bool good) { succeeded = good; }));
    fixture.settle(0.2);
    CHECK(succeeded);
    CHECK(fixture.levelOnGpu(0, 100) == 1);
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("game::TextureStreamer: a scene without any image that can be read settles too")
{
    StreamFixture fixture(2);
    const ExpectedErrors expectedErrors;
    fixture.settle();
    CHECK(fixture.gpu->loadingProgress().failed == 2);
    CHECK(fixture.textures->stats().textures == 0);
    CHECK(fixture.gpu->textureCount() == 0);
}
