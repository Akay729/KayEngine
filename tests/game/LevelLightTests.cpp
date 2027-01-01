// SPDX-License-Identifier: MIT
// game::LevelLight: the lightmaps and the probes of a level, from their cooked files to what the frame draws.
// The files are made here, with the writers of kay-cook.
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/Image.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"
#include "kay/game/ProbeSpheres.h"
#include "kay/import/CookedWriter.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "render/TestBlocks.h"
#include "scene/TestProbes.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::assets::CookedKind;
using kay::assets::LightProbes;
using kay::assets::PixelFormat;
using kay::assets::ReflectionProbes;
using kay::game::LevelLight;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::RenderInstance;
using kay::render::RenderView;
using kay::tests::ExpectedErrors;

constexpr std::string_view kFolder = "content:/cooked";
constexpr kay::Guid kLevel{1, 2};
constexpr kay::Guid kOtherLevel{3, 4};
constexpr kay::Hash128 kKey{5, 6};
// The object with a lightmap: LightmapPlace::node.
constexpr u32 kNode = 7;

// Probes every half a meter from 0 to 4 meters along X, whose light is their x in lux.
[[nodiscard]] LightProbes rampProbes()
{
    return kay::tests::openProbes({Vec3(0.0f, -1.0f, -1.0f), Vec3(4.0f, 1.0f, 1.0f)}, {9, 3, 3},
                                  [](const Vec3& point) { return Vec3(point.x); });
}

// Two rooms side by side.
[[nodiscard]] ReflectionProbes twoReflections()
{
    ReflectionProbes reflections;
    for (u32 i = 0; i < 2; ++i)
    {
        kay::assets::ReflectionProbe& probe = reflections.probes.emplace_back();
        probe.center = {4.0f * static_cast<f32>(i), 1.0f, 0.0f};
        probe.position = probe.center + Vec3(0.5f);
        probe.halfSize = {2.0f, 1.5f, 3.0f};
        probe.fade = 0.25f;
        probe.luminance = 1.0f;
        probe.side = 128;
        probe.image = {13, 1 + i};
    }
    return reflections;
}

// A folder of cooked files, in which the level kLevel has the light of kay-bake, and a device.
struct LightFixture
{
    kay::tests::ScratchDirectory scratch{"kay-level-light"};
    kay::io::FileSystem files;
    std::optional<kay::rhi::Device> device;

    LightFixture()
    {
        REQUIRE(files.mount("content", scratch.path()));
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());

        kay::assets::Lightmaps lightmaps;
        lightmaps.pages.push_back({4, 4, kay::Guid{11, 1}, kay::Guid{12, 1}});
        lightmaps.places.push_back({kNode, 0, 0, 0, 4, 4});
        write(kay::assets::cookedLightmapsGuid(kLevel), CookedKind::Lightmaps,
              kay::import::writeCookedLightmaps(lightmaps, kKey));
        write(lightmaps.pages[0].light, CookedKind::Image, blackBlock(PixelFormat::Bc6h));
        write(lightmaps.pages[0].direction, CookedKind::Image, blackBlock(PixelFormat::Bc7));
        write(kay::assets::cookedLightProbesGuid(kLevel), CookedKind::LightProbes,
              kay::import::writeCookedLightProbes(rampProbes(), kKey));
        const ReflectionProbes reflections = twoReflections();
        write(kay::assets::cookedReflectionsGuid(kLevel), CookedKind::Reflections,
              kay::import::writeCookedReflections(reflections, kKey));
        const auto image = kay::import::writeKtx2(*kay::tests::evenReflection(Vec3(1.0f)), kKey);
        REQUIRE(image.has_value());
        for (const kay::assets::ReflectionProbe& probe : reflections.probes)
        {
            write(probe.image, CookedKind::Image, *image);
        }
    }

    void write(const kay::Guid& guid, CookedKind kind, const std::vector<std::byte>& bytes) const
    {
        const std::filesystem::path path =
            scratch.path() / "cooked" / kay::assets::cookedFileName(guid, kind);
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        REQUIRE(kay::writeBinaryFile(path, bytes));
    }

    [[nodiscard]] static std::vector<std::byte> blackBlock(PixelFormat format)
    {
        kay::assets::Image image;
        image.width = 4;
        image.height = 4;
        image.format = format;
        image.colorSpace = kay::assets::ColorSpace::Linear;
        image.levels = kay::assets::imageLevels(format, 4, 4, 1);
        image.pixels.resize(image.levels[0].size);
        const auto file = kay::import::writeKtx2(image, kKey);
        REQUIRE(file.has_value());
        return *file;
    }
};

// A square of 2 x 2 meters, whose center is at x = 1. With `layout` it can have a lightmap; with `glass` it
// has a second part, transparent.
[[nodiscard]] kay::assets::SceneMesh square(bool layout, bool glass)
{
    kay::assets::SceneMesh mesh;
    mesh.name = "test: square";
    for (const auto& [x, y] :
         {std::pair(0.0f, 0.0f), std::pair(2.0f, 0.0f), std::pair(0.0f, 2.0f), std::pair(2.0f, 2.0f)})
    {
        kay::assets::MeshVertex vertex{};
        vertex.position = {x, 1.0f - y, 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        vertex.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
        mesh.vertices.push_back(vertex);
        if (layout)
        {
            mesh.lightmap.uvs.push_back({0, 0});
        }
    }
    mesh.lightmap.width = layout ? 4 : 0;
    mesh.lightmap.height = layout ? 4 : 0;
    mesh.indices = {0, 2, 1, 1, 2, 3};
    mesh.parts.resize(glass ? 2 : 1);
    mesh.parts[0].indexCount = glass ? 3 : 6;
    mesh.parts[0].material = 0;
    if (glass)
    {
        mesh.parts[1].firstIndex = 3;
        mesh.parts[1].indexCount = 3;
        mesh.parts[1].material = 1;
    }
    kay::assets::computeBounds(mesh);
    return mesh;
}

} // namespace

TEST_CASE("game::LevelLight: the lightmaps and the probes of a level, one after the other")
{
    LightFixture fixture;
    LevelLight light(*fixture.device);
    const ReflectionProbes reflections = twoReflections();
    CHECK(light.reflections().isEmpty());
    CHECK(light.lightmaps().isEmpty());
    CHECK(light.probes().isEmpty());
    CHECK_FALSE(light.isLoading());
    const LightProbes probes = rampProbes();

    SUBCASE("waiting for them")
    {
        REQUIRE(light.load(fixture.files, kFolder, kLevel));
        CHECK_FALSE(light.isLoading());
        CHECK(light.lightmaps().find(kNode) != 0);
        CHECK((light.probes() == probes));
        CHECK_FALSE(light.reflections().isEmpty());
        CHECK((light.reflectionProbes() == reflections));

        // Another level, that kay-bake has never seen, takes them away.
        REQUIRE(light.load(fixture.files, kFolder, kOtherLevel));
        CHECK(light.lightmaps().isEmpty());
        CHECK(light.probes().isEmpty());
        CHECK(light.reflections().isEmpty());
        CHECK(light.reflectionProbes().isEmpty());
    }
    SUBCASE("as they arrive")
    {
        kay::JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 2;
        std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        kay::io::AsyncReader reader(fixture.files, *jobs);
        const auto finish = [&]
        {
            const kay::Stopwatch stopwatch;
            while (light.isLoading() && stopwatch.elapsedSeconds() < 60.0)
            {
                reader.update();
                fixture.device->updateUploads(); // beginFrame, on a device with a window
                light.update();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            REQUIRE_FALSE(light.isLoading());
        };
        // Twice at once: the probes of the first are for nothing, as its lightmaps.
        REQUIRE(light.stream(reader, fixture.files, kFolder, kLevel));
        REQUIRE(light.stream(reader, fixture.files, kFolder, kLevel));
        CHECK(light.isLoading());
        CHECK(light.probes().isEmpty());
        CHECK(light.reflections().isEmpty());
        finish();
        CHECK(light.lightmaps().find(kNode) != 0);
        CHECK((light.probes() == probes));
        CHECK_FALSE(light.reflections().isEmpty());
        CHECK((light.reflectionProbes() == reflections));

        REQUIRE(light.stream(reader, fixture.files, kFolder, kOtherLevel));
        finish();
        light.update();
        CHECK(light.lightmaps().isEmpty());
        CHECK(light.probes().isEmpty());
        CHECK(light.reflections().isEmpty());
        // What was on its way when the level closed does not come back.
        REQUIRE(light.stream(reader, fixture.files, kFolder, kLevel));
        light.clear();
        reader.waitForAll();
        CHECK_FALSE(light.isLoading());
        CHECK(light.probes().isEmpty());
        CHECK(light.reflections().isEmpty());
    }
    SUBCASE("a level that closes")
    {
        REQUIRE(light.load(fixture.files, kFolder, kLevel));
        light.clear();
        CHECK(light.lightmaps().isEmpty());
        CHECK(light.probes().isEmpty());
        CHECK(light.reflections().isEmpty());
        CHECK(light.reflectionProbes().isEmpty());
    }
    SUBCASE("damaged reflection probes: the rest of the light")
    {
        bool isTable = false;
        SUBCASE("the list of them")
        {
            isTable = true;
        }
        SUBCASE("an image") {}
        fixture.write(isTable ? kay::assets::cookedReflectionsGuid(kLevel) : reflections.probes[1].image,
                      isTable ? CookedKind::Reflections : CookedKind::Image, std::vector<std::byte>(100));
        const ExpectedErrors expectedErrors;
        CHECK_FALSE(light.load(fixture.files, kFolder, kLevel));
        CHECK(light.lightmaps().find(kNode) != 0);
        CHECK((light.probes() == probes));
        CHECK(light.reflections().isEmpty());
    }
    SUBCASE("damaged probes: the lightmaps alone")
    {
        fixture.write(kay::assets::cookedLightProbesGuid(kLevel), CookedKind::LightProbes,
                      std::vector<std::byte>(100));
        const ExpectedErrors expectedErrors;
        CHECK_FALSE(light.load(fixture.files, kFolder, kLevel));
        CHECK(light.lightmaps().find(kNode) != 0);
        CHECK(light.probes().isEmpty());
    }
    SUBCASE("damaged lightmaps: nothing changes")
    {
        REQUIRE(light.load(fixture.files, kFolder, kLevel));
        fixture.write(kay::assets::cookedLightmapsGuid(kOtherLevel), CookedKind::Lightmaps,
                      std::vector<std::byte>(100));
        const ExpectedErrors expectedErrors;
        CHECK_FALSE(light.load(fixture.files, kFolder, kOtherLevel));
        CHECK(light.lightmaps().find(kNode) != 0);
        CHECK((light.probes() == probes));
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("game::LevelLight: what the lightmaps do not light has the light of the probes around its center")
{
    LightFixture fixture;
    LevelLight light(*fixture.device);
    kay::render::GpuAssets assets(*fixture.device);
    kay::assets::SceneAsset asset;
    asset.meshes = {square(true, false), square(false, false), square(true, true)};
    asset.materials.resize(2);
    asset.materials[1].alphaMode = kay::assets::AlphaMode::Blend;
    const std::optional<u32> first = assets.addAsset(asset);
    REQUIRE(first.has_value());
    const u32 withLayout = *first;
    const u32 withoutLayout = *first + 1;
    const u32 withGlass = *first + 2;

    RenderView view;
    const auto add = [&view](u32 mesh, u32 lightmap, const Mat4& world) -> RenderInstance&
    {
        RenderInstance& instance = view.instances.emplace_back(mesh, world);
        instance.lightmap = lightmap;
        return instance;
    };
    const auto at = [](f32 x)
    {
        return glm::translate(Mat4(1.0f), Vec3(x, 0.0f, 0.0f));
    };
    // The light expected of each instance, in lux; 0 for one that is left as it is.
    std::vector<f32> expected;
    const auto build = [&]
    {
        view.clear();
        expected.clear();
        add(withLayout, kNode, at(0.0f)); // in the lightmaps
        expected.push_back(0.0f);
        add(withLayout, 0, at(0.25f)); // it can move
        expected.push_back(1.25f);
        add(withLayout, kNode + 1, at(1.0f)); // newer than the lightmaps
        expected.push_back(2.0f);
        add(withoutLayout, kNode, at(1.5f)); // its mesh has no layout any more
        expected.push_back(2.5f);
        add(withGlass, kNode, at(2.0f)); // the glass has no lightmap
        expected.push_back(3.0f);
        // Half as large, and the other way round: its center is at 4 - 0.5.
        add(withLayout, 0, glm::scale(at(4.0f), Vec3(-0.5f, 0.5f, 0.5f)));
        expected.push_back(3.5f);
        add(withLayout, 0, at(0.0f)).shadowOnly = true;
        expected.push_back(0.0f);
        add(withLayout, 0, at(100.0f)); // far from every probe
        expected.push_back(0.0f);
        add(1000, 0, at(0.0f)); // a mesh that is not on the GPU
        expected.push_back(0.0f);
    };

    // A level without light: nothing to give.
    build();
    CHECK(light.lightInstances(view, assets) == 0);
    CHECK(view.ambientLights.empty());

    REQUIRE(light.load(fixture.files, kFolder, kLevel));
    build();
    CHECK(light.lightInstances(view, assets) == 5);
    REQUIRE(view.ambientLights.size() == 5);
    u32 lit = 0;
    for (u32 i = 0; i < view.instances.size(); ++i)
    {
        CAPTURE(i);
        const u32 number = view.instances[i].ambientLight;
        if (expected[i] == 0.0f)
        {
            CHECK(number == 0);
            continue;
        }
        CHECK(number == ++lit);
        REQUIRE(number != 0);
        const Vec3 side = glm::normalize(Vec3(1.0f, 2.0f, 3.0f));
        const Vec3 illuminance = kay::math::valueAt(view.ambientLights[number - 1], side);
        CHECK(illuminance.x == doctest::Approx(expected[i]).epsilon(0.01));
    }

    // The list keeps its memory from frame to frame.
    for (RenderInstance& instance : view.instances)
    {
        instance.ambientLight = 0;
    }
    view.ambientLights.clear();
    kay::tests::AllocationCounter counter;
    lit = light.lightInstances(view, assets);
    counter.stop();
    CHECK(lit == 5);
    INFO(counter.report());
    CHECK(counter.count() == 0);
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("game::addProbeSpheres: a sphere with the light of each probe around the camera")
{
    LightProbes probes = rampProbes();
    // The probe at x = 0.22 in the middle of the other axes is inside something.
    probes.probes[9 + 27].isInside = 1;
    RenderView view;
    view.ambientLights.push_back(kay::tests::uniformLight(Vec3(100.0f))); // of something else
    kay::render::DebugDraw draw;
    constexpr u32 kSphere = 3;

    // The distance between two probes is 4/9 m along X and 2/3 m along the others: 12 times the first reach
    // all of them from the middle.
    view.camera.position = Vec3(2.0f, 0.0f, 0.0f);
    REQUIRE(kay::game::addProbeSpheres(view, draw, probes, kSphere) == probes.probes.size() - 1);
    REQUIRE(view.instances.size() == probes.probes.size() - 1);
    CHECK(view.ambientLights.size() == probes.probes.size());
    for (const RenderInstance& instance : view.instances)
    {
        CHECK(instance.mesh == kSphere);
        CHECK_FALSE(instance.castsShadow);
        CHECK(glm::length(Vec3(instance.world[0])) == doctest::Approx(0.1f * 4.0f / 9.0f));
        REQUIRE(instance.ambientLight > 1);
        REQUIRE(instance.ambientLight <= view.ambientLights.size());
        const Vec3 light =
            kay::math::valueAt(view.ambientLights[instance.ambientLight - 1], Vec3(0.0f, 1.0f, 0.0f));
        CHECK(light.x == doctest::Approx(instance.world[3].x).epsilon(0.01));
    }
    // The cross of the one inside.
    draw.beginFrame(0.0f);
    REQUIRE(draw.lines().size() == 3);
    CHECK((draw.lines()[0].color == kay::render::kDebugRed));

    // From farther away only some are near enough, and from very far none.
    view.instances.clear();
    view.camera.position = Vec3(-3.0f, 0.0f, 0.0f);
    const u32 some = kay::game::addProbeSpheres(view, draw, probes, kSphere);
    CHECK(some > 0);
    CHECK(some < probes.probes.size() - 1);
    for (const RenderInstance& instance : view.instances)
    {
        CHECK(glm::distance(Vec3(instance.world[3]), view.camera.position) <= 12.0f * 4.0f / 9.0f);
    }
    view.camera.position = Vec3(100.0f, 0.0f, 0.0f);
    CHECK(kay::game::addProbeSpheres(view, draw, probes, kSphere) == 0);
}

TEST_CASE("game::addReflectionSpheres: a mirror where each probe was drawn from, and its box")
{
    const ReflectionProbes reflections = twoReflections();
    RenderView view;
    kay::render::DebugDraw draw;
    kay::game::addReflectionSpheres(view, draw, reflections, 3);
    REQUIRE(view.instances.size() == 2);
    for (u32 i = 0; i < 2; ++i)
    {
        const RenderInstance& instance = view.instances[i];
        CHECK(instance.mesh == 3);
        CHECK_FALSE(instance.castsShadow);
        CHECK((Vec3(instance.world[3]) == reflections.probes[i].position));
        CHECK(glm::length(Vec3(instance.world[1])) == doctest::Approx(kay::game::kMirrorSphereRadius));
    }
    draw.beginFrame(0.0f);
    CHECK(draw.lines().size() == 24);
    const kay::assets::SceneAsset mirror = kay::game::makeMirrorSphere();
    REQUIRE(mirror.materials.size() == 1);
    CHECK(mirror.materials[0].metallicFactor == 1.0f);
    CHECK(mirror.materials[0].roughnessFactor == 0.0f);
}
