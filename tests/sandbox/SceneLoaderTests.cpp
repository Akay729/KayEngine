// SPDX-License-Identifier: MIT
// The sandbox loads a cooked scene while the frames go on (sandbox/src/SceneLoader.h, compiled into the
// tests): the scene is placed at once, and its meshes and images end up on the GPU like those of the scene
// that is loaded whole.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <doctest/doctest.h>

#include "Cooker.h"
#include "SceneLoader.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/render/GpuAssets.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::render::GpuAssets;
using kay::render::GpuMesh;
using kay::sandbox::SceneLoader;
using kay::sandbox::SceneSetup;
using kay::tests::ExpectedErrors;

constexpr std::string_view kScene = "scene.gltf";

// The content folder with the scene of tests/import/data/, cooked, and what reads it.
struct Content
{
    kay::tests::ScratchDirectory scratch{"kay-scene-loader"};
    std::optional<kay::JobSystem> jobs;
    kay::io::FileSystem files;
    kay::sandbox::SceneFolders folders;

    Content()
    {
        const std::filesystem::path scenes = scratch.path() / "scenes";
        std::error_code error;
        std::filesystem::create_directories(scenes, error);
        for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
        {
            REQUIRE(std::filesystem::copy_file(
                std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / name, scenes / name, error));
        }
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 3;
        jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        kay::cook::CookOptions options;
        options.contentFolder = scratch.path();
        options.cookedFolder = scratch.path() / kay::assets::kCookedFolder;
        const ExpectedErrors expectedErrors; // the test scene warns on purpose
        {
            const kay::physics::PhysicsLibrary physics; // the shapes for the collisions need it
            REQUIRE(kay::cook::cookContent(options, *jobs).has_value());
        }
        REQUIRE(files.mount("content", scratch.path()));
        folders.content = scratch.path();
        folders.source = scratch.path();
        folders.cooked = &files;
    }

    [[nodiscard]] SceneSetup setUp(bool stream)
    {
        folders.stream = stream;
        const ExpectedErrors expectedErrors;
        std::optional<SceneSetup> setup = kay::sandbox::setUpScene(kScene, folders, &*jobs);
        REQUIRE(setup.has_value());
        return std::move(*setup);
    }
};

[[nodiscard]] std::optional<kay::rhi::Device> createTestDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return kay::rhi::Device::create(desc);
}

void load(kay::rhi::Device& device, SceneLoader& loader)
{
    for (u32 i = 0; i < 1000000 && !loader.isDone(); ++i)
    {
        device.updateUploads(); // beginFrame, on a device with a window
        loader.update();
        loader.addFrameTime(static_cast<double>(1 + i % 3));
    }
    REQUIRE(loader.isDone());
}

} // namespace

TEST_CASE("sandbox::SceneLoader: the same scene as the one that is loaded whole")
{
    Content content;
    const SceneSetup whole = content.setUp(false);
    CHECK_FALSE(whole.toLoad);
    const SceneSetup streamed = content.setUp(true);
    REQUIRE(streamed.toLoad);
    REQUIRE(streamed.cooked.has_value());

    // Before anything has been loaded: the nodes, the lights and where the camera starts.
    CHECK(streamed.asset.nodes.size() == whole.asset.nodes.size());
    CHECK(streamed.lights.size() == whole.lights.size());
    CHECK((streamed.start.position == whole.start.position));
    CHECK((streamed.start.target == whole.start.target));
    CHECK((kay::sandbox::sceneBounds(streamed.asset) == kay::sandbox::sceneBounds(whole.asset)));

    std::optional<kay::rhi::Device> device = createTestDevice();
    REQUIRE(device.has_value());
    GpuAssets assets(*device);
    const ExpectedErrors expectedErrors;
    const std::optional<u32> firstWhole = assets.addAsset(whole.asset);
    REQUIRE(firstWhole.has_value());
    {
        SceneLoader loader(content.files, *content.jobs, assets);
        const u32 first = loader.start(kay::sandbox::kCookedPath, streamed.cooked->parts);
        CHECK(first == whole.asset.meshes.size());
        CHECK(loader.progress().total == whole.asset.meshes.size() + whole.asset.images.size());
        CHECK_FALSE(loader.isDone());
        load(*device, loader);
        CHECK(loader.progress().failed == 0);
        REQUIRE(loader.times().has_value());
        CHECK(loader.times()->frames > 0);
        CHECK(loader.times()->longestFrame >= loader.times()->medianFrame);

        CHECK(assets.textureCount() == 2 * whole.asset.images.size());
        const u32 materials = static_cast<u32>(whole.asset.materials.size());
        for (u32 i = 0; i < whole.asset.meshes.size(); ++i)
        {
            CAPTURE(i);
            const GpuMesh& expected = assets.mesh(*firstWhole + i);
            const GpuMesh& mesh = assets.mesh(first + i);
            CHECK((mesh.bounds == expected.bounds));
            REQUIRE(mesh.parts.size() == expected.parts.size());
            for (usize part = 0; part < mesh.parts.size(); ++part)
            {
                CHECK(mesh.parts[part].indexCount == expected.parts[part].indexCount);
                CHECK(mesh.parts[part].material == expected.parts[part].material + materials);
            }
        }
    }
    CHECK(device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::SceneLoader: a file that is missing leaves the rest")
{
    Content content;
    const SceneSetup setup = content.setUp(true);
    REQUIRE(setup.cooked.has_value());
    std::error_code error;
    REQUIRE(std::filesystem::remove(
        content.scratch.path() / kay::assets::kCookedFolder /
            kay::assets::cookedFileName(setup.cooked->parts.images[0], kay::assets::CookedKind::Image),
        error));

    std::optional<kay::rhi::Device> device = createTestDevice();
    REQUIRE(device.has_value());
    GpuAssets assets(*device);
    const ExpectedErrors expectedErrors;
    SceneLoader loader(content.files, *content.jobs, assets);
    static_cast<void>(loader.start(kay::sandbox::kCookedPath, setup.cooked->parts));
    load(*device, loader);
    CHECK(loader.progress().failed == 1);
    CHECK(loader.progress().ready + 1 == loader.progress().total);
    CHECK(device->validationMessageCount() == 0u);
}
