// SPDX-License-Identifier: MIT
// kay-bake (tools/bake/program/BakeCommand.h, compiled into the tests): the lightmaps of a level, from what
// kay-cook has made of it to what the game reads. On a GPU without ray queries the test says so and checks
// nothing.
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "BakeCommand.h"
#include "ScopedLogLevel.h"
#include "bake/RayQueries.h"
#include "cook/ContentFixture.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"
#include "kay/import/LightmapFile.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

using kay::usize;
using kay::bake::BakeReport;
using kay::tests::Content;
using kay::tests::ExpectedErrors;
using kay::tests::hasRayQueries;
using kay::tests::importTestLevel;
using kay::tests::kLevelPath;
using kay::tests::saveLevel;
using kay::tests::sourceLevel;

TEST_CASE("bake::bakeLevel: the lightmaps of a level, from its cooked files to those of the game")
{
    if (!hasRayQueries())
    {
        return;
    }
    const Content content;
    REQUIRE(importTestLevel(content));
    std::optional<kay::scene::Level> level = sourceLevel(content);
    REQUIRE(level.has_value());
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.mass = 0.0f;
    }
    level->reflections.side = 128;
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);

    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    REQUIRE(jobs.has_value());
    kay::bake::BakeOptions options;
    options.contentFolder = content.folder();
    options.level = kLevelPath;
    options.shaderFolder = KAY_SHADER_DIR;
    options.samples = 4;
    options.light.sky = {100.0f, 200.0f, 400.0f};
    std::vector<kay::f32> steps;
    options.onProgress = [&steps](kay::f32 done, kay::f64 secondsLeft)
    {
        steps.push_back(done);
        CHECK(secondsLeft >= 0.0);
    };
    std::optional<BakeReport> report = kay::bake::bakeLevel(options, *jobs);
    REQUIRE(report.has_value());
    CHECK_FALSE(report->upToDate);
    // It says at least when the rays are over, once.
    REQUIRE_FALSE(steps.empty());
    CHECK(std::ranges::is_sorted(steps));
    CHECK(steps.back() == 1.0f);
    CHECK(std::ranges::count(steps, 1.0f) == 1);
    const auto lit = static_cast<usize>(std::ranges::count(kay::scene::lightmapNodes(*level), true));
    CHECK(report->objects == lit);
    CHECK(report->pages == 1);
    CHECK(report->texels > 0);
    CHECK(report->probes > 0);
    CHECK(report->reflections == 1); // the level has no cells

    // Once there, it is not computed again, but with other settings.
    report = kay::bake::bakeLevel(options, *jobs);
    REQUIRE(report.has_value());
    CHECK(report->upToDate);
    options.samples = 5;
    report = kay::bake::bakeLevel(options, *jobs);
    REQUIRE(report.has_value());
    CHECK_FALSE(report->upToDate);

    // In the background the steps are shorter, and the light is the same.
    const std::filesystem::path file = content.folder() / kay::import::lightmapFilePath(kLevelPath);
    const auto before = kay::readBinaryFile(file);
    REQUIRE(before.has_value());
    options.force = true;
    options.background = true;
    REQUIRE(kay::bake::bakeLevel(options, *jobs).has_value());
    CHECK((kay::readBinaryFile(file) == before));
    options.force = false;

    // What the game reads: a place for each object, and a page that is not black.
    CHECK(content.cook().failed == 0);
    const auto lightmaps = kay::assets::openCookedLightmaps(content.files(), "content:/.cooked",
                                                            content.index().find(kLevelPath)->guid);
    REQUIRE(lightmaps.has_value());
    CHECK(lightmaps->places.size() == lit);
    const auto probes = kay::assets::openCookedLightProbes(content.files(), "content:/.cooked",
                                                           content.index().find(kLevelPath)->guid);
    REQUIRE(probes.has_value());
    CHECK(probes->probes.size() == report->probes);
    CHECK(std::ranges::any_of(probes->probes, [](const kay::assets::LightProbe& probe)
                              { return probe.illuminance().coefficients[0].z > 0.0f; }));
    const auto reflections = kay::assets::openCookedReflections(content.files(), "content:/.cooked",
                                                                content.index().find(kLevelPath)->guid);
    REQUIRE(reflections.has_value());
    REQUIRE(reflections->probes.size() == 1);
    CHECK(reflections->probes[0].side == 128);
    CHECK(reflections->probes[0].luminance > 0.0f);
    REQUIRE(lightmaps->pages.size() == 1);
    const auto light =
        kay::assets::loadCookedImage(content.files(), "content:/.cooked", lightmaps->pages[0].light);
    REQUIRE(light.has_value());
    CHECK((light->format == kay::assets::PixelFormat::Bc6h));
    CHECK(std::ranges::any_of(light->pixels, [](std::byte value) { return value != std::byte{0}; }));

    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());
        kay::game::LevelLight levelLight(*device);
        REQUIRE(levelLight.load(content.files(), "content:/.cooked", content.index().find(kLevelPath)->guid));
        const kay::render::GpuLightmaps& onGpu = levelLight.lightmaps();
        CHECK_FALSE(onGpu.isEmpty());
        CHECK_FALSE(levelLight.probes().isEmpty());
        CHECK_FALSE(levelLight.reflections().isEmpty());
        for (const kay::assets::LightmapPlace& place : lightmaps->places)
        {
            CHECK(onGpu.find(place.node) != 0);
        }
        CHECK(device->validationMessageCount() == 0);
    }

    // A level that kay-cook has not seen like this, and one that is not there.
    const ExpectedErrors expectedErrors;
    level->nodes[0].position.y += 1.0f;
    saveLevel(content, *level);
    CHECK_FALSE(kay::bake::bakeLevel(options, *jobs).has_value());
    options.level = "levels/other.level.json";
    CHECK_FALSE(kay::bake::bakeLevel(options, *jobs).has_value());
    options.level = "scenes/scene.gltf";
    CHECK_FALSE(kay::bake::bakeLevel(options, *jobs).has_value());
}
