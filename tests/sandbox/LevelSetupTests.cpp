// SPDX-License-Identifier: MIT
// What --level opens (sandbox/src/SceneSetup.h and SceneLights.h, compiled into the tests): a level whose
// meshes come from two glTF files, both the scene of tests/import/data/.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ContentReloader.h"
#include "Cooker.h"
#include "LevelImporter.h"
#include "SceneLights.h"
#include "SceneLoader.h"
#include "SceneSetup.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "cook/TestLightmaps.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"
#include "kay/import/LightmapFile.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"
#include "scene/TestProbes.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::math::Vec3;
using kay::sandbox::LevelLights;
using kay::sandbox::SceneSetup;
using kay::scene::Entity;
using kay::scene::Level;
using kay::scene::LevelNode;
using kay::scene::LightSource;
using kay::scene::Scene;
using kay::scene::Transform;
using kay::tests::ExpectedErrors;

// Probes in one place of a level, with this light.
[[nodiscard]] kay::assets::LightProbes testProbes(const Vec3& illuminance)
{
    return kay::tests::openProbes({Vec3(0.0f), Vec3(1.0f)}, {2, 2, 2},
                                  [&illuminance](const Vec3&) { return illuminance; });
}

// A content folder with the same glTF file twice, in scenes/ and in more/, and levels/both.level.json, which
// has the nodes of both and a place to start.
struct LevelContent
{
    ExpectedErrors expectedErrors; // the test scene warns on purpose
    kay::tests::ScratchDirectory scratch{"kay-level-setup"};
    std::optional<kay::JobSystem> jobs;
    kay::io::FileSystem files;
    kay::sandbox::SceneFolders folders;
    Level level;

    LevelContent()
    {
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 3;
        jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        level = importScene("scenes");
        const Level more = importScene("more");
        level.models.push_back(more.models.at(0));
        const auto count = static_cast<u32>(level.nodes.size());
        for (LevelNode node : more.nodes)
        {
            node.id += count;
            node.parent += node.parent != 0 ? count : 0;
            node.name += " again";
            level.nodes.push_back(std::move(node));
        }
        LevelNode& start = level.nodes.emplace_back();
        start.id = kay::scene::unusedId(level);
        start.name = "Start";
        start.position = {1.0f, 0.5f, 2.0f};
        start.rotation = glm::angleAxis(kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f));
        start.start = true;
        write(level);
        cook();
        REQUIRE(files.mount("content", scratch.path()));
        folders.content = scratch.path();
        folders.source = scratch.path() / "nowhere";
        folders.cooked = &files;
    }

    [[nodiscard]] std::filesystem::path levelPath() const
    {
        return scratch.path() / "levels" / "both.level.json";
    }

    [[nodiscard]] Level importScene(std::string_view folder) const
    {
        std::error_code error;
        std::filesystem::create_directories(scratch.path() / folder, error);
        for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
        {
            REQUIRE(std::filesystem::copy_file(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" /
                                                   name,
                                               scratch.path() / folder / name, error));
        }
        kay::cook::LevelImportOptions options;
        options.contentFolder = scratch.path();
        options.scene = std::string(folder) + "/scene.gltf";
        options.level = "levels/both.level.json";
        options.replace = true;
        REQUIRE(kay::cook::importLevel(options));
        std::optional<Level> imported =
            kay::scene::levelFromText(kay::readTextFile(levelPath()).value_or(""), "test");
        REQUIRE(imported.has_value());
        return std::move(*imported);
    }

    void write(const Level& changed) const
    {
        const std::optional<std::string> text = kay::scene::levelToText(changed);
        REQUIRE(text.has_value());
        REQUIRE(kay::writeBinaryFile(levelPath(), std::as_bytes(std::span(*text))));
    }

    void cook()
    {
        kay::cook::CookOptions options;
        options.contentFolder = scratch.path();
        options.cookedFolder = scratch.path() / kay::assets::kCookedFolder;
        const kay::physics::PhysicsLibrary physics; // the shapes for the collisions need it
        const std::optional<kay::cook::CookReport> report = kay::cook::cookContent(options, *jobs);
        REQUIRE(report.has_value());
        REQUIRE(report->failed == 0);
    }

    [[nodiscard]] SceneSetup setUp()
    {
        std::optional<SceneSetup> setup = kay::sandbox::setUpLevel("both", folders, &*jobs);
        REQUIRE(setup.has_value());
        return std::move(*setup);
    }
};

void checkSameNodes(const kay::assets::SceneAsset& actual, const kay::assets::SceneAsset& expected)
{
    REQUIRE(actual.nodes.size() == expected.nodes.size());
    for (usize i = 0; i < actual.nodes.size(); ++i)
    {
        CAPTURE(i);
        CHECK(actual.nodes[i].name == expected.nodes[i].name);
        CHECK(actual.nodes[i].mesh == expected.nodes[i].mesh);
        CHECK(actual.nodes[i].light == expected.nodes[i].light);
        CHECK(actual.nodes[i].worldTransform == expected.nodes[i].worldTransform);
    }
}

// The materials and the images of a mesh of the second file follow those of the first.
void checkTwoModels(const kay::assets::SceneAsset& asset)
{
    const usize meshes = asset.meshes.size() / 2;
    const auto materials = static_cast<u32>(asset.materials.size() / 2);
    REQUIRE(asset.meshes.size() == 2 * meshes);
    REQUIRE(asset.materials.size() == 2 * materials);
    for (usize i = 0; i < meshes; ++i)
    {
        const auto& first = asset.meshes[i].parts;
        const auto& second = asset.meshes[meshes + i].parts;
        REQUIRE(first.size() == second.size());
        for (usize part = 0; part < first.size(); ++part)
        {
            CHECK(first[part].material < materials);
            CHECK(second[part].material == first[part].material + materials);
        }
    }
}

} // namespace

TEST_CASE("sandbox::resolveLevelPath: an existing file as it is, any other name in the folder of the levels")
{
    const kay::tests::ScratchDirectory scratch("kay-level-path");
    const std::filesystem::path file = scratch.path() / "mine.level.json";
    REQUIRE(kay::writeBinaryFile(file, {}));
    CHECK(kay::sandbox::resolveLevelPath(file.string(), "levels") == file);
    CHECK(kay::sandbox::resolveLevelPath("room", "levels") ==
          std::filesystem::path("levels") / "room.level.json");
    CHECK(kay::sandbox::resolveLevelPath("room.level.json", "levels") ==
          std::filesystem::path("levels") / "room.level.json");
}

TEST_CASE("sandbox::setUpLevel: cooked, while the frames go on, and from the sources")
{
    LevelContent content;
    const SceneSetup whole = content.setUp();
    CHECK(whole.fromFile);
    CHECK_FALSE(whole.toLoad);
    CHECK(whole.name == "both.level.json");
    REQUIRE(whole.level.has_value());
    CHECK((*whole.level == content.level));
    REQUIRE(whole.cooked.has_value());
    CHECK_FALSE(whole.cooked->scene.has_value());
    CHECK(kay::sandbox::cookedScenes(*whole.cooked).size() == 2);
    CHECK(whole.asset.nodes.size() == content.level.nodes.size());
    checkTwoModels(whole.asset);
    // Its lights stay on their nodes.
    CHECK(whole.lights.empty());
    CHECK(whole.asset.lights.size() == 4);
    CHECK(whole.lightsSavePaths == std::vector<std::filesystem::path>{content.levelPath()});
    // Standing where the level says, and looking where it does: along -X.
    CHECK(whole.start.position.x == doctest::Approx(1.0f));
    CHECK(whole.start.position.y > 1.5f);
    CHECK(whole.start.position.z == doctest::Approx(2.0f));
    CHECK(whole.start.target.x < whole.start.position.x - 0.5f);
    CHECK(whole.start.target.z == doctest::Approx(2.0f));

    content.folders.stream = true;
    const SceneSetup streamed = content.setUp();
    CHECK(streamed.toLoad);
    checkSameNodes(streamed.asset, whole.asset);
    CHECK((streamed.start.position == whole.start.position));
    content.folders.stream = false;

    content.folders.cooked = nullptr;
    const SceneSetup fromSources = content.setUp();
    CHECK_FALSE(fromSources.cooked.has_value());
    checkSameNodes(fromSources.asset, whole.asset);
    checkTwoModels(fromSources.asset);
    content.folders.cooked = &content.files;

    // By its path, which is the one of the content too, and elsewhere: read from its source, with the models
    // that are cooked.
    const std::filesystem::path elsewhere = content.scratch.path() / "elsewhere.level.json";
    std::error_code error;
    REQUIRE(std::filesystem::copy_file(content.levelPath(), elsewhere, error));
    const auto given = kay::sandbox::setUpLevel(elsewhere.string(), content.folders, &*content.jobs);
    REQUIRE(given.has_value());
    checkSameNodes(given->asset, whole.asset);
    CHECK(given->lightsSavePaths == std::vector<std::filesystem::path>{elsewhere});

    CHECK_FALSE(kay::sandbox::setUpLevel("missing", content.folders, &*content.jobs).has_value());
}

TEST_CASE("sandbox::SceneLoader: the two models of a level, each with its materials")
{
    LevelContent content;
    const SceneSetup whole = content.setUp();
    content.folders.stream = true;
    const SceneSetup streamed = content.setUp();
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
    REQUIRE(device.has_value());
    kay::render::GpuAssets assets(*device);
    const std::optional<u32> expected = assets.addAsset(whole.asset);
    REQUIRE(expected.has_value());

    std::optional<kay::sandbox::SceneLoader> loader;
    loader.emplace(content.files, *content.jobs, assets);
    const u32 first = loader->start(kay::sandbox::kCookedPath, streamed.cooked->parts);
    const kay::Stopwatch stopwatch;
    while (!loader->isDone() && stopwatch.elapsedSeconds() < 60.0)
    {
        device->updateUploads(); // beginFrame, on a device with a window
        loader->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(loader->isDone());
    CHECK(loader->progress().failed == 0);
    loader.reset();
    const auto materials = static_cast<u32>(whole.asset.materials.size());
    for (u32 i = 0; i < whole.asset.meshes.size(); ++i)
    {
        CAPTURE(i);
        const auto& loaded = assets.mesh(first + i).parts;
        const auto& wanted = assets.mesh(*expected + i).parts;
        REQUIRE(loaded.size() == wanted.size());
        for (usize part = 0; part < loaded.size(); ++part)
        {
            CHECK(loaded[part].indexCount == wanted[part].indexCount);
            CHECK(loaded[part].material == wanted[part].material + materials);
        }
    }

    // A change to the second file arrives too.
    kay::sandbox::ContentReloader reloader(content.files, *content.jobs, assets);
    reloader.start(kay::sandbox::kCookedPath, *whole.cooked, assets.assetOf(first),
                   kay::assets::kAnyImageSize);
    const std::filesystem::path source = content.scratch.path() / "more" / "scene.gltf";
    std::string text = kay::readTextFile(source).value_or("");
    const std::string_view from = "\"roughnessFactor\": 0.75";
    const usize at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), "\"roughnessFactor\": 0.5");
    REQUIRE(reloader.watch(
        {content.scratch.path(), content.scratch.path() / kay::assets::kCookedFolder, KAY_COOK_COMMAND}));
    REQUIRE(kay::writeBinaryFile(source, std::as_bytes(std::span(text))));
    const kay::Stopwatch waiting;
    while (reloader.reloadCount() == 0 && waiting.elapsedSeconds() < 60.0)
    {
        device->updateUploads();
        reloader.update(kay::assets::kAnyImageSize);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CAPTURE(reloader.status());
    CHECK(reloader.reloadCount() == 1);
    CHECK(reloader.status().starts_with("the materials in "));
    CHECK(device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::SceneLoader: the light of a level, and the one that takes its place")
{
    LevelContent content;
    for (LevelNode& node : content.level.nodes)
    {
        node.mass = 0.0f; // what moves has none
    }
    content.write(content.level);
    content.cook();
    content.folders.stream = true;
    SceneSetup setup = content.setUp();
    REQUIRE(setup.cooked->levelGuid.has_value());
    const kay::Guid level = *setup.cooked->levelGuid;
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
    REQUIRE(device.has_value());
    kay::render::GpuAssets assets(*device);
    kay::game::LevelLight light(*device);
    const kay::render::GpuLightmaps& lightmaps = light.lightmaps();
    const auto runUntil = [&device](const std::function<bool()>& done)
    {
        const kay::Stopwatch stopwatch;
        while (!done() && stopwatch.elapsedSeconds() < 60.0)
        {
            device->updateUploads(); // beginFrame, on a device with a window
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(done());
    };
    const auto load = [&]
    {
        kay::sandbox::SceneLoader loader(content.files, *content.jobs, assets);
        const u32 first = loader.start(kay::sandbox::kCookedPath, setup.cooked->parts);
        loader.startLight(kay::sandbox::kCookedPath, level, light);
        runUntil(
            [&loader]
            {
                loader.update();
                return loader.isDone();
            });
        return first;
    };

    // A level that kay-bake has not seen: none, and that is fine.
    static_cast<void>(load());
    CHECK(lightmaps.isEmpty());
    CHECK(light.probes().isEmpty());

    // The loader has finished only when they are there too.
    const std::filesystem::path file = content.scratch.path() / "levels" / "both.lightmaps";
    kay::import::BakedLightmaps baked = kay::tests::testLightmaps(content.files, content.level);
    REQUIRE(baked.places.size() > 2);
    baked.probes = testProbes(Vec3(10.0f, 20.0f, 30.0f));
    REQUIRE(kay::import::writeLightmapFile(file, baked, *content.jobs));
    content.cook();
    const u32 first = load();
    CHECK_FALSE(light.isLoading());
    CHECK((light.probes() == baked.probes));
    for (const kay::import::BakedPlace& place : baked.places)
    {
        CHECK(lightmaps.find(place.place.node) != 0);
    }

    // kay-bake makes others, without one of the objects: they take the place of those in use.
    kay::sandbox::ContentReloader reloader(content.files, *content.jobs, assets);
    reloader.start(kay::sandbox::kCookedPath, *setup.cooked, assets.assetOf(first),
                   kay::assets::kAnyImageSize);
    reloader.followLight(light);
    REQUIRE(reloader.watch(
        {content.scratch.path(), content.scratch.path() / kay::assets::kCookedFolder, KAY_COOK_COMMAND}));
    const u32 removed = baked.places.back().place.node;
    baked.places.pop_back();
    REQUIRE(kay::import::writeLightmapFile(file, baked, *content.jobs));
    runUntil(
        [&reloader]
        {
            reloader.update(kay::assets::kAnyImageSize);
            return reloader.reloadCount() == 1;
        });
    CHECK(reloader.status().starts_with("the baked light in "));
    CHECK(lightmaps.find(removed) == 0);
    CHECK(lightmaps.find(baked.places.front().place.node) != 0);
    CHECK((light.probes() == baked.probes));

    // Other probes alone.
    baked.probes = testProbes(Vec3(30.0f, 20.0f, 10.0f));
    REQUIRE(kay::import::writeLightmapFile(file, baked, *content.jobs));
    runUntil(
        [&reloader]
        {
            reloader.update(kay::assets::kAnyImageSize);
            return reloader.reloadCount() == 2;
        });
    CHECK((light.probes() == baked.probes));
    CHECK(device->validationMessageCount() == 0u);
}

TEST_CASE("sandbox::LevelLights: the lights that change in the scene go back to their nodes")
{
    LevelContent content;
    const SceneSetup setup = content.setUp();
    Scene scene;
    const std::vector<Entity> entities = scene.addAsset(setup.asset);
    LevelLights lights(*setup.level, entities);

    // Nothing has changed: the same file, to the last digit.
    const std::string before = kay::readTextFile(content.levelPath()).value_or("");
    scene.updateTransforms();
    REQUIRE(lights.save(scene, setup.lightsSavePaths));
    CHECK(kay::readTextFile(content.levelPath()) == before);

    const auto placeOf = [&content](std::string_view name)
    {
        const auto node = std::ranges::find(content.level.nodes, name, &LevelNode::name);
        REQUIRE(node != content.level.nodes.end());
        return static_cast<usize>(node - content.level.nodes.begin());
    };
    const usize lamp = placeOf("Lamp");
    const usize sun = placeOf("Sun");
    const usize panel = placeOf("PanelNode");
    scene.world().get<LightSource>(entities[lamp])->light.intensity = 5.0f;
    scene.world()
        .get<Transform>(entities[lamp])
        ->set(glm::translate(kay::math::Mat4(1.0f), Vec3(0.0f, 2.0f, 1.0f)));
    // The physics moves what is not a light, and the level does not care.
    scene.world()
        .get<Transform>(entities[panel])
        ->set(glm::translate(kay::math::Mat4(1.0f), Vec3(50.0f, 0.0f, 0.0f)));
    scene.world().destroy(entities[sun]);
    kay::import::PlacedLight added;
    added.light.name = "New";
    added.light.intensity = 9.0f;
    added.position = {1.0f, 2.0f, 3.0f};
    const Entity newLight = kay::sandbox::addLight(scene, added);
    scene.updateTransforms();
    REQUIRE(lights.save(scene, setup.lightsSavePaths));

    Level expected = content.level;
    expected.nodes[lamp].light->intensity = 5.0f;
    expected.nodes[lamp].position = {0.0f, 2.0f, 1.0f};
    expected.nodes.erase(expected.nodes.begin() + static_cast<std::ptrdiff_t>(sun));
    REQUIRE(lights.level().nodes.size() == expected.nodes.size() + 1);
    for (usize i = 0; i < expected.nodes.size(); ++i)
    {
        CAPTURE(expected.nodes[i].name);
        CHECK((lights.level().nodes[i] == expected.nodes[i]));
    }
    const LevelNode& node = lights.level().nodes.back();
    CHECK(node.name == "New");
    CHECK(node.id == kay::scene::unusedId(content.level));
    CHECK(node.light->intensity == 9.0f);
    CHECK(node.position.y == doctest::Approx(2.0f));
    const auto saved = kay::scene::levelFromText(kay::readTextFile(content.levelPath()).value_or(""), "test");
    REQUIRE(saved.has_value());
    CHECK((*saved == lights.level()));

    // The one that was added is the same node from now on.
    scene.world().get<LightSource>(newLight)->light.intensity = 10.0f;
    lights.update(scene);
    CHECK(lights.level().nodes.size() == expected.nodes.size() + 1);
    CHECK(lights.level().nodes.back().light->intensity == 10.0f);
}
