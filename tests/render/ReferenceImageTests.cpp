// SPDX-License-Identifier: MIT
// The images of the engine against saved ones, tests/render/references/*.png: a change of the renderer that
// changes the image cannot go unnoticed. NVIDIA FLIP compares them, which weighs the differences as the eye
// does when it goes from one image to the other on the same screen.
//
// The saved images come from llvmpipe, which draws the same everywhere. Another GPU rounds in other ways:
// there the limits are wider.
//
// When a test fails, the new image and the map of the differences (black where there are none, yellow where
// they are the largest) are in the folder that the log names. When the change is wanted, look at them, then
// take the new images and look at what git says has changed:
//
//     KAY_UPDATE_REFERENCES=1 KAY_GPU=llvmpipe ./build/release/bin/kay-tests --test-case="render: the saved*"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <FLIP.h>
#include <doctest/doctest.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>

#include "SceneLights.h"
#include "SceneSetup.h"
#include "kay/assets/Image.h"
#include "kay/core/Environment.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/game/SceneView.h"
#include "kay/import/ImageFile.h"
#include "kay/math/Math.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Scene.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::math::Vec3;
using kay::render::AntiAliasing;
using kay::render::GBufferView;
using kay::render::RenderSettings;

constexpr u32 kWidth = 480;
constexpr u32 kHeight = 270;
constexpr usize kPixels = usize{kWidth} * kHeight;

// RGBA, sRGB, kWidth x kHeight.
using Pixels = std::vector<std::byte>;

// How far an image may be from the saved one. FLIP gives each pixel an error from 0 to 1.
struct Limits
{
    f32 mean = 0.0f; // of the whole image: a little everywhere
    f64 wrong = 0.0; // the part of the pixels above kWrong: something small that is no longer there
};
constexpr f32 kWrong = 0.1f;
// llvmpipe gives the same image to the last bit, here; a little room for another version of it. A sharpening
// 30% stronger is 0.001 already, a specular light 10% stronger 0.007.
constexpr Limits kSameGpu = {0.0004f, 0.0005};
// One level out of 255 in a flat area is 0.03 already: here only what changes the look of the image shows.
constexpr Limits kAnotherGpu = {0.04f, 0.01};

struct Difference
{
    f32 mean = 0.0f;
    f64 wrong = 0.0;
    std::vector<f32> map; // the error of each pixel
};

[[nodiscard]] std::vector<f32> linearColors(std::span<const std::byte> pixels)
{
    std::vector<f32> colors;
    colors.reserve(kPixels * 3);
    for (usize i = 0; i < kPixels * 4; ++i)
    {
        if (i % 4 != 3)
        {
            const f32 value = static_cast<f32>(std::to_integer<u8>(pixels[i])) / 255.0f;
            colors.push_back(value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f));
        }
    }
    return colors;
}

[[nodiscard]] Difference compare(std::span<const std::byte> reference, std::span<const std::byte> image)
{
    Difference difference;
    const std::vector<f32> expected = linearColors(reference);
    const std::vector<f32> actual = linearColors(image);
    FLIP::Parameters parameters;
    f32* map = nullptr;
    FLIP::evaluate(expected.data(), actual.data(), static_cast<int>(kWidth), static_cast<int>(kHeight), false,
                   parameters, false, true, difference.mean, &map);
    const std::unique_ptr<f32[]> owner(map);
    difference.map.assign(map, map + kPixels);
    difference.wrong =
        static_cast<f64>(std::ranges::count_if(difference.map, [](f32 error) { return error > kWrong; })) /
        static_cast<f64>(kPixels);
    return difference;
}

[[nodiscard]] bool writePng(const std::filesystem::path& path, std::span<const std::byte> rgba)
{
    std::vector<std::byte> rgb;
    rgb.reserve(kPixels * 3);
    for (usize i = 0; i < kPixels * 4; ++i)
    {
        if (i % 4 != 3)
        {
            rgb.push_back(rgba[i]);
        }
    }
    std::vector<std::byte> file;
    const auto append = [](void* context, void* data, int size)
    {
        const std::byte* const bytes = static_cast<const std::byte*>(data);
        auto& out = *static_cast<std::vector<std::byte>*>(context);
        out.insert(out.end(), bytes, bytes + size);
    };
    return stbi_write_png_to_func(append, &file, static_cast<int>(kWidth), static_cast<int>(kHeight), 3,
                                  rgb.data(), static_cast<int>(kWidth * 3)) != 0 &&
           kay::writeBinaryFile(path, file);
}

// The colors of FLIP's own maps, stretched so that the largest error is the brightest: the small ones would
// be too dark to see.
[[nodiscard]] Pixels colorsOf(std::span<const f32> map)
{
    const f32 largest = std::max(*std::ranges::max_element(map), 1e-6f);
    Pixels pixels;
    pixels.reserve(map.size() * 4);
    for (const f32 error : map)
    {
        const FLIP::color3& color =
            FLIP::MapMagma[static_cast<usize>(std::lround(std::clamp(error / largest, 0.0f, 1.0f) * 255.0f))];
        for (const f32 channel : {color.x, color.y, color.z, 1.0f})
        {
            pixels.push_back(static_cast<std::byte>(std::lround(channel * 255.0f)));
        }
    }
    return pixels;
}

// A scene of the sandbox, and a camera that stands still in front of it.
struct Studio
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::render::GpuAssets> assets;
    std::optional<kay::render::Renderer> renderer;
    std::optional<kay::render::TexturePool> pool;
    kay::rhi::TextureHandle output;
    kay::scene::Scene scene;

    // `argument` as --scene takes it.
    explicit Studio(std::string_view argument)
    {
        kay::rhi::DeviceDesc deviceDesc;
        deviceDesc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(deviceDesc);
        REQUIRE(device.has_value());
        const auto setup = kay::sandbox::setUpScene(argument, {});
        REQUIRE(setup.has_value());
        assets.emplace(*device);
        const std::optional<u32> firstMesh = assets->addAsset(setup->asset);
        REQUIRE(firstMesh.has_value());
        kay::scene::AssetPlacement placement;
        placement.firstMesh = *firstMesh;
        scene.addAsset(setup->asset, placement);
        for (const kay::import::PlacedLight& light : setup->lights)
        {
            kay::sandbox::addLight(scene, light);
        }
        kay::sandbox::addFallbackLight(scene);
        scene.camera().position = setup->start.position;
        scene.camera().lookAt(setup->start.target);
        scene.camera().verticalFov = setup->start.verticalFov;
        scene.updateTransforms();

        kay::rhi::TextureDesc outputDesc;
        outputDesc.width = kWidth;
        outputDesc.height = kHeight;
        outputDesc.format = kay::rhi::Format::Rgba8Srgb;
        outputDesc.usage = kay::rhi::TextureUsage::ColorAttachment | kay::rhi::TextureUsage::CopySource;
        outputDesc.debugName = "test: output";
        output = device->createTexture(outputDesc);
        REQUIRE(output.isValid());
        pool.emplace(*device);
    }

    // The last of `frames` frames, drawn by a renderer that remembers none of those before. With `step` the
    // camera gets where it is from that far away, in the last frame.
    [[nodiscard]] Pixels draw(const RenderSettings& settings, u32 frames, const Vec3& step = Vec3(0.0f))
    {
        kay::render::RendererDesc desc;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.outputFormat = kay::rhi::Format::Rgba8Srgb;
        renderer.reset();
        renderer = kay::render::Renderer::create(*device, desc);
        REQUIRE(renderer.has_value());
        kay::render::RenderView view;
        const Vec3 position = scene.camera().position;
        std::optional<kay::math::Mat4> clipFromWorld; // of the frame before
        for (u32 frame = 0; frame < frames; ++frame)
        {
            scene.camera().position = frame + 1 == frames ? position : position - step;
            kay::game::fillRenderView(scene, static_cast<f32>(kWidth) / static_cast<f32>(kHeight), view);
            view.camera.previousClipFromWorld = clipFromWorld;
            clipFromWorld = view.camera.projection * view.camera.view;
            kay::render::RenderGraph graph;
            const kay::render::GraphTexture target =
                graph.importTexture(output, kay::rhi::TextureState::ColorAttachment, "test: output");
            REQUIRE(
                renderer->addFrame(graph, {target, {kWidth, kHeight}}, view, *assets, settings).has_value());
            bool executed = false;
            REQUIRE(device->submitImmediate(
                [&](kay::rhi::CommandList& commands)
                {
                    commands.transition(output, kay::rhi::TextureState::ColorAttachment);
                    executed = graph.execute(*pool, commands);
                }));
            REQUIRE(executed);
        }
        std::optional<Pixels> pixels = device->readTexture(output, 0);
        REQUIRE(pixels.has_value());
        REQUIRE(pixels->size() == kPixels * 4);
        return std::move(*pixels);
    }
};

// What the sandbox draws with, but for what would change from a run to the next.
[[nodiscard]] RenderSettings stillSettings(f32 ev100)
{
    RenderSettings settings;
    kay::render::Renderer::declarePasses(settings);
    settings.exposure.mode = kay::render::ExposureMode::Manual;
    settings.exposure.ev100 = ev100;
    settings.dynamicResolution.enabled = false;
    return settings;
}

// Checks `image` against references/`name`.png, or saves it there with KAY_UPDATE_REFERENCES.
void checkImage(const std::string& name, const Pixels& image, const kay::rhi::GpuInfo& gpu)
{
    CAPTURE(name);
    const std::filesystem::path references =
        std::filesystem::path(KAY_TEST_DATA_DIR) / "render" / "references";
    const std::filesystem::path path = references / (name + ".png");
    const bool sameGpu = gpu.type == kay::rhi::GpuType::Cpu;
    if (kay::environmentVariable("KAY_UPDATE_REFERENCES"))
    {
        REQUIRE_MESSAGE(sameGpu, "the saved images come from llvmpipe: KAY_GPU=llvmpipe");
        CHECK(writePng(path, image));
        return;
    }
    kay::assets::ImageLoadOptions options;
    options.generateMips = false;
    const auto reference = kay::import::loadImage(path, options);
    REQUIRE(reference.has_value());
    REQUIRE((reference->width == kWidth && reference->height == kHeight));
    const Difference difference = compare(std::span(reference->pixels).first(kPixels * 4), image);
    const Limits limits = sameGpu ? kSameGpu : kAnotherGpu;
    const bool good = difference.mean <= limits.mean && difference.wrong <= limits.wrong;
    INFO(name, ": mean difference ", difference.mean, ", ", difference.wrong * 100.0,
         "% of the pixels wrong");
    CHECK(difference.mean <= limits.mean);
    CHECK(difference.wrong <= limits.wrong);
    if (!good)
    {
        const std::filesystem::path folder = KAY_TEST_IMAGE_DIR;
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        CHECK(writePng(folder / (name + ".png"), image));
        CHECK(writePng(folder / (name + "-difference.png"), colorsOf(difference.map)));
        MESSAGE("the image and its differences are in ", folder.string());
    }
}

// The image of a target of the G-buffer: "level-shadow-map" for `scene` "level".
void checkView(Studio& studio, std::string_view scene, GBufferView view, RenderSettings settings,
               const Vec3& step = Vec3(0.0f))
{
    settings.gbufferView = view;
    settings.antiAliasing = view == GBufferView::MsaaEdges ? AntiAliasing::Msaa : AntiAliasing::None;
    std::string name(scene);
    name.push_back('-');
    for (const char letter : kay::render::toString(view))
    {
        name.push_back(letter == ' ' ? '-' : static_cast<char>(std::tolower(static_cast<u8>(letter))));
    }
    checkImage(name, studio.draw(settings, view == GBufferView::Velocity ? 2 : 1, step),
               studio.device->gpuInfo());
}

// A corner of the first room of tests/scene/data/level.glb: edges at every angle, near and far.
struct LevelStudio : Studio
{
    LevelStudio()
        : Studio((std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb").string())
    {
        REQUIRE(kay::sandbox::chooseShadowLight(scene, "room-01 ceiling"));
        scene.camera().position = Vec3(14.2f, 2.2f, 10.5f);
        scene.camera().lookAt(Vec3(10.0f, 0.5f, 6.3f));
    }
};

[[nodiscard]] RenderSettings levelSettings()
{
    RenderSettings settings = stillSettings(2.0f);
    // Less than in the sandbox, so that the lamps and their shadows show.
    settings.ambientLuminance = 0.5f;
    settings.depthViewRange = 20.0f;
    return settings;
}

struct AntiAliasingCase
{
    const char* name;
    AntiAliasing antiAliasing;
    f32 resolutionScale;
    u32 frames;
};

} // namespace

TEST_CASE("render: the saved images of the spheres and of their materials")
{
    Studio studio(kay::sandbox::kSphereGridName);
    for (const GBufferView view : {GBufferView::Final, GBufferView::Albedo, GBufferView::Normal,
                                   GBufferView::Roughness, GBufferView::Metallic})
    {
        checkView(studio, "spheres", view, stillSettings(8.0f));
    }
    CHECK(studio.device->validationMessageCount() == 0);
}

// The occlusion of the maps has no scene to show it, and tests/render/GBufferViewTests.cpp checks it; the
// views of the lightmaps are in LightmapViewTests.cpp, and their light in tests/bake/CornellTests.cpp.
TEST_CASE("render: the saved images of the other views of a level")
{
    LevelStudio studio;
    for (const GBufferView view : {GBufferView::AmbientOcclusion, GBufferView::Depth, GBufferView::ShadowMap,
                                   GBufferView::MsaaEdges, GBufferView::LightCount})
    {
        checkView(studio, "level", view, levelSettings());
    }
    checkView(studio, "level", GBufferView::Velocity, levelSettings(), Vec3(0.1f, 0.02f, 0.05f));
    CHECK(studio.device->validationMessageCount() == 0);
}

TEST_CASE("render: the saved images of a level with every antialiasing")
{
    LevelStudio studio;
    // The temporal ones take the frames to settle: the jitter comes back to where it was after 16.
    for (const AntiAliasingCase& which : {AntiAliasingCase{"none", AntiAliasing::None, 1.0f, 1},
                                          AntiAliasingCase{"ssaa", AntiAliasing::None, 2.0f, 1},
                                          AntiAliasingCase{"msaa", AntiAliasing::Msaa, 1.0f, 1},
                                          AntiAliasingCase{"fxaa", AntiAliasing::Fxaa, 1.0f, 1},
                                          AntiAliasingCase{"smaa", AntiAliasing::Smaa, 1.0f, 1},
                                          AntiAliasingCase{"taa", AntiAliasing::Taa, 1.0f, 16},
                                          AntiAliasingCase{"taa-67", AntiAliasing::Taa, 0.67f, 16},
                                          AntiAliasingCase{"fsr3-67", AntiAliasing::Fsr3, 0.67f, 16},
                                          AntiAliasingCase{"sgsr2-67", AntiAliasing::Sgsr2, 0.67f, 16}})
    {
        RenderSettings settings = levelSettings();
        settings.antiAliasing = which.antiAliasing;
        settings.resolutionScale = which.resolutionScale;
        checkImage(std::string("level-") + which.name, studio.draw(settings, which.frames),
                   studio.device->gpuInfo());
    }
    CHECK(studio.device->validationMessageCount() == 0);
}
