// SPDX-License-Identifier: MIT
// The sandbox shows what changes in the content (sandbox/src/ContentReloader.h, compiled into the tests):
// with the real kay-cook, on a copy of the scene of tests/import/data/.
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include <doctest/doctest.h>

#include "ContentReloader.h"
#include "Cooker.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/TextureStreamer.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/render/GpuAssets.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f64;
using kay::u32;
using kay::usize;
using kay::render::GpuAssets;
using kay::sandbox::ContentReloader;
using kay::tests::ExpectedErrors;

// Generous, for slow machines and the sanitizers.
constexpr f64 kTimeoutSeconds = 60.0;

[[nodiscard]] std::filesystem::path testFile(std::string_view name)
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / name;
}

// The texture of the cube, 256x256 pixels: larger than the images of the scene.
[[nodiscard]] std::filesystem::path largeImage()
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content" / "textures" / "checker.png";
}

struct FixtureOptions
{
    bool largeImage = false; // in place of a small one
    bool package = false;
    bool streaming = false; // a TextureStreamer has the images
};

// A content folder with the scene, cooked and on the GPU, and what follows its changes.
struct Fixture
{
    ExpectedErrors expectedErrors; // the test scene warns on purpose
    kay::tests::ScratchDirectory scratch{"kay-content-reloader"};
    std::optional<kay::JobSystem> jobs;
    kay::io::FileSystem files;
    std::optional<kay::rhi::Device> device;
    std::optional<GpuAssets> assets;
    std::optional<kay::game::TextureStreamer> textures; // with FixtureOptions::streaming
    std::optional<ContentReloader> reloader;
    u32 firstMesh = 0;
    u32 imageCount = 0;

    explicit Fixture(const FixtureOptions& wanted = {})
    {
        std::error_code error;
        std::filesystem::create_directories(scratch.path() / "scenes", error);
        for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
        {
            copy(testFile(name), name);
        }
        if (wanted.largeImage)
        {
            copy(largeImage(), "rgba_2x2.png");
        }
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 3;
        jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        kay::cook::CookOptions options;
        options.contentFolder = scratch.path();
        options.cookedFolder = cookedFolder();
        const std::filesystem::path package = cookedFolder() / "content.kpak";
        if (wanted.package)
        {
            options.package = package;
        }
        {
            const kay::physics::PhysicsLibrary physics; // the shapes for the collisions need it
            REQUIRE(kay::cook::cookContent(options, *jobs).has_value());
        }
        REQUIRE((wanted.package ? files.mountPackage("content", package)
                                : files.mount("content", scratch.path())));

        kay::sandbox::SceneFolders folders;
        folders.content = scratch.path();
        folders.source = scratch.path();
        folders.cooked = &files;
        std::optional<kay::sandbox::SceneSetup> setup =
            kay::sandbox::setUpScene("scene.gltf", folders, &*jobs);
        REQUIRE(setup.has_value());
        REQUIRE(setup->cooked.has_value());
        imageCount = static_cast<u32>(setup->asset.images.size());

        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());
        assets.emplace(*device);
        // Another one before it, so that not every number is the first.
        REQUIRE(assets->addAsset(setup->asset).has_value());
        reloader.emplace(files, *jobs, *assets);
        if (wanted.streaming)
        {
            const kay::render::LoadingAsset loading = assets->beginAsset(setup->asset);
            firstMesh = loading.firstMesh;
            for (u32 i = 0; i < setup->asset.meshes.size(); ++i)
            {
                assets->addMesh(loading.id, i,
                                std::make_shared<const kay::assets::SceneMesh>(setup->asset.meshes[i]));
            }
            textures.emplace(*device, files, *jobs, *assets);
            textures->addScene(kay::sandbox::kCookedPath, setup->cooked->parts, loading);
            reloader->followTextures(*textures);
        }
        else
        {
            const std::optional<u32> first = assets->addAsset(setup->asset);
            REQUIRE(first.has_value());
            firstMesh = *first;
        }
        reloader->start(kay::sandbox::kCookedPath, std::move(*setup->cooked), assets->assetOf(firstMesh),
                        kay::assets::kAnyImageSize);
    }

    [[nodiscard]] std::filesystem::path cookedFolder() const
    {
        return scratch.path() / kay::assets::kCookedFolder;
    }

    void copy(const std::filesystem::path& from, std::string_view to) const
    {
        std::error_code error;
        REQUIRE(std::filesystem::copy_file(from, scratch.path() / "scenes" / to,
                                           std::filesystem::copy_options::overwrite_existing, error));
    }

    void write(std::string_view name, std::string_view text) const
    {
        REQUIRE(kay::writeBinaryFile(scratch.path() / "scenes" / name, std::as_bytes(std::span(text))));
    }

    // Changes the text of the scene, which must have `from`.
    void edit(std::string_view from, std::string_view to) const
    {
        std::string text = kay::readTextFile(scratch.path() / "scenes" / "scene.gltf").value_or("");
        const usize at = text.find(from);
        REQUIRE(at != std::string::npos);
        write("scene.gltf", text.replace(at, from.size(), to));
    }

    // What a frame loop does, until `done` says so.
    void runUntil(const std::function<bool()>& done, u32 maxImageSize = kay::assets::kAnyImageSize)
    {
        const kay::Stopwatch stopwatch;
        while (!done() && stopwatch.elapsedSeconds() < kTimeoutSeconds)
        {
            device->updateUploads(); // beginFrame, on a device with a window
            reloader->update(maxImageSize);
            if (textures)
            {
                textures->update();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(done());
    }
};

} // namespace

TEST_CASE("sandbox::ContentReloader: what is saved is cooked and takes the place of what was there")
{
    FixtureOptions options;
    SUBCASE("textures that are there whole") {}
    SUBCASE("textures that a TextureStreamer has")
    {
        options.streaming = true;
    }
    Fixture fixture(options);
    ContentReloader& reloader = *fixture.reloader;
    REQUIRE(reloader.watch({fixture.scratch.path(), fixture.cookedFolder(), KAY_COOK_COMMAND}));
    fixture.runUntil([&] { return fixture.assets->loadingProgress().isDone(); });
    const u32 textures = fixture.device->memoryStats().liveTextures;
    const u32 pieces = fixture.assets->loadingProgress().total;
    CHECK(reloader.isIdle());

    // An image, used once for each color space: the two textures change, the others do not.
    fixture.copy(largeImage(), "rgba_2x2.png");
    fixture.runUntil([&] { return reloader.reloadCount() == 1; });
    CAPTURE(reloader.status());
    CHECK(reloader.status().find(" image") != std::string::npos);
    CHECK(reloader.status().find("materials") == std::string::npos);
    CHECK(fixture.device->memoryStats().liveTextures == textures);
    CHECK(fixture.assets->loadingProgress().total - pieces < fixture.imageCount);
    CHECK(fixture.assets->loadingProgress().failed == 0);
    fixture.runUntil([&] { return reloader.isIdle(); });

    // A material of the scene.
    fixture.edit("\"roughnessFactor\": 0.75", "\"roughnessFactor\": 0.5");
    fixture.runUntil([&] { return reloader.reloadCount() == 2; });
    CHECK(reloader.status().starts_with("the materials in "));

    // One that cannot be cooked leaves what there was, and the next one goes on.
    fixture.write("orange_16x8.jpg", "not an image");
    fixture.runUntil([&] { return reloader.status().starts_with("kay-cook failed"); });
    fixture.runUntil([&] { return reloader.isIdle(); });
    CHECK(reloader.reloadCount() == 2);
    fixture.copy(largeImage(), "orange_16x8.jpg");
    fixture.runUntil([&] { return reloader.reloadCount() == 3; });
    CHECK(reloader.status().find(" image") != std::string::npos);

    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::ContentReloader: what needs a new start is said")
{
    Fixture fixture;
    ContentReloader& reloader = *fixture.reloader;
    REQUIRE(reloader.watch({fixture.scratch.path(), fixture.cookedFolder(), KAY_COOK_COMMAND}));
    fixture.edit("\"translation\": [\n    1,", "\"translation\": [\n    5,");
    fixture.runUntil([&] { return !reloader.status().empty(); });
    CHECK(reloader.status() == "Start again to see the new meshes, nodes or lights");
    fixture.runUntil([&] { return reloader.isIdle(); });
    CHECK(reloader.reloadCount() == 0);
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::ContentReloader: the images follow the largest size of the textures")
{
    FixtureOptions options;
    options.largeImage = true;
    SUBCASE("of a folder") {}
    SUBCASE("of a package")
    {
        options.package = true;
    }
    Fixture fixture(options);
    ContentReloader& reloader = *fixture.reloader;
    const auto memory = [&]
    {
        return fixture.device->memoryStats()
            .videoMemoryByCategory[static_cast<usize>(kay::rhi::MemoryCategory::Textures)];
    };
    const kay::u64 before = memory();
    // Without anybody who watches the sources.
    fixture.runUntil([&] { return reloader.reloadCount() == 1; }, 16);
    CHECK(reloader.status().starts_with(std::to_string(fixture.imageCount) + " image"));
    CHECK(memory() < before);
    fixture.runUntil([&] { return reloader.reloadCount() == 2; });
    CHECK(memory() == before);
    CHECK(fixture.device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::ContentReloader: a folder that cannot be watched")
{
    Fixture fixture;
    CHECK_FALSE(fixture.reloader->watch(
        {fixture.scratch.path() / "missing", fixture.cookedFolder(), KAY_COOK_COMMAND}));
    fixture.reloader->update(kay::assets::kAnyImageSize);
    CHECK(fixture.reloader->isIdle());
}
