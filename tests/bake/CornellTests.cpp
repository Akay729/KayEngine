// SPDX-License-Identifier: MIT
// The whole way of the lightmaps, from a glTF file to the image of the game: the box of data/make_cornell.py,
// which kay-cook and kay-bake prepare and the Renderer draws, against a saved image. Nothing lights it but
// its panel, which is no lamp: without the lightmaps it is black.
//
// data/cornell.png was made by this test, with 4,096 samples instead of its own. When something changes the
// image on purpose, look at the new one before taking it:
//
//     export RADV_EXPERIMENTAL=emulate_rt KAY_CORNELL_SAMPLES=4096 KAY_CORNELL_IMAGE=/tmp/cornell.ppm
//     ./build/release/bin/kay-tests --test-case="bake::bakeLevel: the Cornell box*"
//     magick /tmp/cornell.ppm tests/bake/data/cornell.png
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "BakeCommand.h"
#include "LevelImporter.h"
#include "ScopedLogLevel.h"
#include "bake/RayQueries.h"
#include "cook/ContentFixture.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Environment.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLightmaps.h"
#include "kay/game/SceneView.h"
#include "kay/import/ImageFile.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::math::Vec3;

constexpr u32 kSize = 192;     // pixels a side of the image
constexpr u32 kSamples = 1024; // a second on the Radeon of workstation1, seven on llvmpipe
constexpr const char* kLevelPath = "levels/cornell.level.json";
constexpr const char* kCooked = "content:/.cooked";

// RGBA, sRGB, kSize pixels a side.
using Pixels = std::vector<std::byte>;

// Of a square of 9 pixels a side: each channel as it is in the file, from 0 to 255.
[[nodiscard]] Vec3 averageAround(const Pixels& pixels, u32 x, u32 y)
{
    Vec3 sum(0.0f);
    for (u32 row = y - 4; row <= y + 4; ++row)
    {
        for (u32 column = x - 4; column <= x + 4; ++column)
        {
            const std::byte* const pixel = pixels.data() + (usize{row} * kSize + column) * 4;
            sum += Vec3(static_cast<f32>(pixel[0]), static_cast<f32>(pixel[1]), static_cast<f32>(pixel[2]));
        }
    }
    return sum / 81.0f;
}

void writePpm(const std::filesystem::path& path, const Pixels& pixels)
{
    const std::string header = std::format("P6\n{} {}\n255\n", kSize, kSize);
    std::vector<std::byte> file(header.size());
    std::memcpy(file.data(), header.data(), header.size());
    for (usize i = 0; i < pixels.size(); ++i)
    {
        if (i % 4 != 3)
        {
            file.push_back(pixels[i]);
        }
    }
    REQUIRE(kay::writeBinaryFile(path, file));
}

// The level of the box as the game loads and draws it, in front of its open side.
struct CornellView
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::render::GpuAssets> assets;
    std::optional<kay::render::GpuLightmaps> lightmaps;
    std::optional<kay::render::Renderer> renderer;
    std::optional<kay::render::TexturePool> pool;
    kay::rhi::TextureHandle output;
    kay::scene::Scene scene;
    kay::render::RenderSettings settings;

    CornellView(const kay::tests::Content& content, kay::JobSystem& jobs)
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(deviceDesc);
        REQUIRE(device.has_value());
        const kay::assets::CookedIndex index = content.index();
        REQUIRE(index.find(kLevelPath) != nullptr);
        const kay::Guid guid = index.find(kLevelPath)->guid;
        const auto level = kay::scene::openCookedLevel(content.files(), kCooked, guid);
        REQUIRE(level.has_value());
        auto parts = kay::scene::openLevelParts(content.files(), kCooked, *level, kLevelPath);
        REQUIRE(parts.has_value());
        const auto asset =
            kay::assets::loadCookedParts(content.files(), kCooked, std::move(*parts), kLevelPath, &jobs);
        REQUIRE(asset.has_value());
        assets.emplace(*device);
        const std::optional<u32> firstMesh = assets->addAsset(*asset);
        REQUIRE(firstMesh.has_value());
        lightmaps.emplace(*device);
        REQUIRE(kay::game::loadLightmaps(content.files(), kCooked, guid, *lightmaps));
        kay::scene::AssetPlacement placement;
        placement.firstMesh = *firstMesh;
        scene.addAsset(*asset, placement);
        scene.updateTransforms();
        // The open side fills the image, and a little is left around it.
        scene.camera().position = Vec3(0.0f, 1.0f, 1.8f);

        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kSize;
        outputDesc.height = kSize;
        outputDesc.format = kay::rhi::Format::Rgba8Srgb;
        outputDesc.usage = kay::rhi::TextureUsage::ColorAttachment | kay::rhi::TextureUsage::CopySource;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = outputDesc.format;
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        pool.emplace(*device);
        kay::render::Renderer::declarePasses(settings);
        settings.antiAliasing = kay::render::AntiAliasing::None;
        settings.exposure.mode = kay::render::ExposureMode::Manual;
        settings.exposure.ev100 = 6.0f;
        settings.ambientLuminance = 0.0f;
        settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);
    }

    [[nodiscard]] Pixels draw(bool withLightmaps = true)
    {
        kay::render::RenderView view;
        kay::game::fillRenderView(scene, 1.0f, view);
        kay::render::RenderGraph graph;
        const kay::render::GraphTexture target =
            graph.importTexture(output, kay::rhi::TextureState::ColorAttachment, "Output");
        REQUIRE(renderer
                    ->addFrame(graph, {target, {kSize, kSize}}, view, *assets, settings, nullptr,
                               withLightmaps ? &*lightmaps : nullptr)
                    .has_value());
        bool executed = false;
        REQUIRE(device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.transition(output, kay::rhi::TextureState::ColorAttachment);
                executed = graph.execute(*pool, commands);
            }));
        REQUIRE(executed);
        std::optional<Pixels> pixels = device->readTexture(output, 0);
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == usize{kSize} * kSize * 4);
        return std::move(*pixels);
    }
};

} // namespace

TEST_CASE("bake::bakeLevel: the Cornell box is as in the saved image")
{
    if (!kay::tests::hasRayQueries())
    {
        return;
    }
    const kay::tests::Content content;
    const std::filesystem::path data = std::filesystem::path(KAY_TEST_DATA_DIR) / "bake" / "data";
    std::error_code error;
    REQUIRE(
        std::filesystem::copy_file(data / "cornell.glb", content.folder() / "scenes" / "cornell.glb", error));
    kay::cook::LevelImportOptions importOptions;
    importOptions.contentFolder = content.folder();
    importOptions.scene = "scenes/cornell.glb";
    importOptions.level = kLevelPath;
    REQUIRE(kay::cook::importLevel(importOptions));
    CHECK(content.cook().failed == 0);

    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    REQUIRE(jobs.has_value());
    kay::bake::BakeOptions options;
    options.contentFolder = content.folder();
    options.level = kLevelPath;
    options.shaderFolder = KAY_SHADER_DIR;
    options.samples = kSamples;
    if (const auto samples = kay::environmentVariable("KAY_CORNELL_SAMPLES"))
    {
        std::from_chars(samples->data(), samples->data() + samples->size(), options.samples);
    }
    const auto report = kay::bake::bakeLevel(options, *jobs);
    REQUIRE(report.has_value());
    CHECK(report->objects == 8);
    CHECK(content.cook().failed == 0);

    CornellView view(content, *jobs);
    const Pixels image = view.draw();
    if (const auto path = kay::environmentVariable("KAY_CORNELL_IMAGE"))
    {
        writePpm(*path, image);
    }

    // The walls give their color to what is near them: the floor is redder on the left, greener on the right.
    const Vec3 left = averageAround(image, 24, 180);
    const Vec3 right = averageAround(image, 168, 180);
    CAPTURE(left.x);
    CAPTURE(left.y);
    CAPTURE(right.x);
    CAPTURE(right.y);
    CHECK(left.x / left.y > 1.1f * right.x / right.y);

    // Without the lightmaps only the panel is there, as in the game before them.
    const Pixels dark = view.draw(false);
    CHECK(averageAround(dark, 24, 180).x < 1.0f);
    view.settings.lightmaps = false;
    CHECK((view.draw() == dark));

    kay::assets::ImageLoadOptions imageOptions;
    imageOptions.generateMips = false;
    const auto saved = kay::import::loadImage(data / "cornell.png", imageOptions);
    REQUIRE(saved.has_value());
    REQUIRE(saved->width == kSize);
    REQUIRE(saved->height == kSize);
    REQUIRE(saved->pixels.size() >= image.size());
    f64 sum = 0.0;
    u32 far = 0; // the pixels that anybody would see to be others
    for (usize pixel = 0; pixel < image.size(); pixel += 4)
    {
        int largest = 0;
        for (usize channel = 0; channel < 3; ++channel)
        {
            const int difference = std::abs(static_cast<int>(image[pixel + channel]) -
                                            static_cast<int>(saved->pixels[pixel + channel]));
            sum += difference;
            largest = std::max(largest, difference);
        }
        far += largest > 16 ? 1u : 0u;
    }
    const f64 mean = sum / (3.0 * kSize * kSize);
    MESSAGE("the image is " << mean << " levels of 255 from the saved one, and " << far
                            << " pixels are more than 16 away");
    CHECK(mean < 2.0);
    CHECK(far < kSize * kSize / 200);
    CHECK(view.device->validationMessageCount() == 0);
}
