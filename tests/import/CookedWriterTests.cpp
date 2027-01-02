// SPDX-License-Identifier: MIT
// The cooked files: what kay::import writes, kay::assets reads back, and refuses when it is damaged.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/CookedRecords.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/assets/SphereGrid.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/CookedWriter.h"
#include "kay/import/Gltf.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/LightmapUnwrap.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/scene/Level.h"

using kay::f32;
using kay::Guid;
using kay::Hash128;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::ColorSpace;
using kay::assets::CookedHeader;
using kay::assets::CookedKind;
using kay::assets::CookedReader;
using kay::assets::Image;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::PixelFormat;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::math::Vec3;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

using Bytes = std::vector<std::byte>;

constexpr Hash128 kKey{0x1111222233334444ull, 0x5555666677778888ull};

[[nodiscard]] SceneMesh sphereMesh()
{
    const kay::assets::Mesh sphere = kay::assets::makeSphere(0.5f, 48, 24);
    SceneMesh mesh;
    mesh.name = "Sphere";
    mesh.vertices = sphere.vertices;
    mesh.indices.assign(sphere.indices.begin(), sphere.indices.end());
    // Two parts, one for each half.
    MeshPart part;
    part.indexCount = static_cast<u32>(mesh.indices.size() / 6 * 3);
    part.material = 0;
    mesh.parts.push_back(part);
    part.firstIndex = part.indexCount;
    part.indexCount = static_cast<u32>(mesh.indices.size()) - part.firstIndex;
    part.material = kay::assets::kNoIndex;
    mesh.parts.push_back(part);
    REQUIRE((kay::import::unwrapLightmap(mesh, {24.0f}) == kay::import::LightmapLayoutSource::Computed));
    kay::import::optimizeMesh(mesh);
    REQUIRE(mesh.parts[0].lodCount > 0);
    REQUIRE(mesh.parts[0].uvDensity > 0.0f);
    return mesh;
}

[[nodiscard]] Image smallImage()
{
    Bytes pixels(usize{13} * 7 * 4);
    for (usize i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<std::byte>(i * 7);
    }
    return kay::assets::imageFromPixels(13, 7, std::move(pixels), "test");
}

// The KTX2 file of `image`.
[[nodiscard]] Bytes ktx2Of(const Image& image)
{
    const std::optional<Bytes> file = kay::import::writeKtx2(image, kKey);
    REQUIRE(file.has_value());
    return *file;
}

// The scene of the tests, with every kind of thing in it.
[[nodiscard]] SceneAsset testScene()
{
    const ExpectedErrors expectedErrors;
    std::optional<SceneAsset> scene =
        kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / "scene.gltf");
    REQUIRE(scene.has_value());
    // Two cells with a different number of planes, which need not make sense, and two portals.
    for (const char* const name : {"room-01", "room-02"})
    {
        kay::assets::Cell& cell = scene->cells.emplace_back();
        cell.name = name;
        const f32 side = 3.0f + static_cast<f32>(scene->cells.size());
        cell.bounds = {Vec3(-side), Vec3(side, 2.0f, 0.5f)};
        for (usize i = 0; i < 3 + scene->cells.size(); ++i)
        {
            cell.planes.push_back({Vec3(0.0f, static_cast<f32>(i), 1.0f), side});
        }
    }
    for (const u32 corners : {3u, 5u})
    {
        kay::assets::Portal& portal = scene->portals.emplace_back();
        portal.name = std::format("room-01.room-02.{}", corners);
        portal.cells = {corners == 3 ? 0u : 1u, corners == 3 ? 1u : 0u};
        for (u32 i = 0; i < corners; ++i)
        {
            portal.corners.emplace_back(static_cast<f32>(i), 0.25f, static_cast<f32>(corners));
        }
    }
    return std::move(*scene);
}

[[nodiscard]] std::vector<Guid> newGuids(usize count)
{
    std::vector<Guid> guids(count);
    std::ranges::generate(guids, kay::createGuid);
    return guids;
}

void checkSameParts(const SceneMesh& actual, const SceneMesh& expected)
{
    REQUIRE(actual.parts.size() == expected.parts.size());
    for (usize i = 0; i < actual.parts.size(); ++i)
    {
        CAPTURE(i);
        const MeshPart& a = actual.parts[i];
        const MeshPart& b = expected.parts[i];
        CHECK(a.firstIndex == b.firstIndex);
        CHECK(a.indexCount == b.indexCount);
        CHECK(a.material == b.material);
        CHECK(a.closed == b.closed);
        CHECK(a.uvDensity == b.uvDensity);
        CHECK((a.bounds == b.bounds));
        REQUIRE(a.lodCount == b.lodCount);
        for (u32 lod = 0; lod < a.lodCount; ++lod)
        {
            CHECK(a.lods[lod].firstIndex == b.lods[lod].firstIndex);
            CHECK(a.lods[lod].indexCount == b.lods[lod].indexCount);
            CHECK(a.lods[lod].error == b.lods[lod].error);
        }
    }
    CHECK((actual.bounds == expected.bounds));
}

// The indices as triangles that start from their smallest one: the codec may turn a triangle.
[[nodiscard]] std::vector<u32> turned(std::vector<u32> indices)
{
    for (usize first = 0; first < indices.size(); first += 3)
    {
        const auto begin = indices.begin() + static_cast<std::ptrdiff_t>(first);
        std::rotate(begin, std::min_element(begin, begin + 3), begin + 3);
    }
    return indices;
}

[[nodiscard]] bool sameVertices(const std::vector<MeshVertex>& a, const std::vector<MeshVertex>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(MeshVertex)) == 0;
}

// `file`, a KTX2, with its hash computed again, when the hash still has its place.
void signKtx2(Bytes& file)
{
    const std::string key = std::string(kay::assets::kKtx2HashKey) + '\0';
    const auto found = std::ranges::search(file, std::as_bytes(std::span(key))).begin();
    if (static_cast<usize>(file.end() - found) >= key.size() + 32)
    {
        const auto at = static_cast<usize>(found - file.begin()) + key.size();
        const std::span<std::byte> digits = std::span(file).subspan(at, 32);
        const std::string hash = kay::toString(kay::assets::ktx2ContentHash(file, digits));
        REQUIRE(hash.size() == digits.size());
        std::memcpy(digits.data(), hash.data(), digits.size());
    }
}

// `file` with its hash computed again, as if it had been written like this.
void sign(CookedKind kind, Bytes& file)
{
    if (kind == CookedKind::Image)
    {
        signKtx2(file);
    }
    else if (file.size() >= sizeof(CookedHeader))
    {
        const u64 size = file.size();
        std::memcpy(file.data() + offsetof(CookedHeader, fileSize), &size, sizeof(size));
        const u64 hash =
            kay::hash64(std::span<const std::byte>(file).subspan(kay::assets::kCookedHashedFrom));
        std::memcpy(file.data() + offsetof(CookedHeader, contentHash), &hash, sizeof(hash));
    }
}

// Reads `file` as what it is; true when it is accepted.
[[nodiscard]] bool read(CookedKind kind, const Bytes& file)
{
    switch (kind)
    {
        case CookedKind::Scene:
            return kay::assets::readCookedScene(file, "test").has_value();
        case CookedKind::Mesh:
            return kay::assets::readCookedMesh(file, "test").has_value();
        case CookedKind::Image:
            return kay::assets::readKtx2(file, "test").has_value();
        case CookedKind::Collision:
            return kay::assets::readCookedCollision(file, "test").has_value();
        case CookedKind::Level:
            return kay::scene::readCookedLevel(file, "test").has_value();
        case CookedKind::Lightmaps:
            return kay::assets::readCookedLightmaps(file, "test").has_value();
        case CookedKind::LightProbes:
            return kay::assets::readCookedLightProbes(file, "test").has_value();
        case CookedKind::Reflections:
            return kay::assets::readCookedReflections(file, "test").has_value();
    }
    return false;
}

// Bytes that no physics wrote: the reader does not look into them.
[[nodiscard]] kay::assets::CookedCollision testCollision()
{
    kay::assets::CookedCollision collision;
    collision.format = 7;
    for (u32 i = 0; i < 100; ++i)
    {
        collision.surface.push_back(static_cast<std::byte>(i));
        collision.solid.push_back(static_cast<std::byte>(i * 3));
    }
    collision.solid.resize(33);
    return collision;
}

[[nodiscard]] kay::scene::Level testLevel()
{
    kay::scene::Level level;
    level.models.push_back({newGuids(1)[0], "scenes/room.glb"});
    for (u32 id = 1; id <= 3; ++id)
    {
        kay::scene::LevelNode& node = level.nodes.emplace_back();
        node.id = id;
        node.parent = id - 1;
        node.name = "Node";
        node.light.emplace();
    }
    level.cells = {{"a", Vec3(0.0f), Vec3(1.0f), {}}, {"b", Vec3(1.0f), Vec3(2.0f), {}}};
    level.portals = {{"a.b", "a", "b", {Vec3(1.0f), {1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}}};
    level.settings = {{"r.bloom", "off"}};
    return level;
}

[[nodiscard]] kay::assets::Lightmaps testLightmaps()
{
    const std::vector<kay::Guid> images = newGuids(4);
    kay::assets::Lightmaps lightmaps;
    lightmaps.pages = {{64, 32, images[0], images[1]}, {8, 2048, images[2], images[3]}};
    lightmaps.places = {{2, 0, 0, 0, 64, 32}, {5, 1, 4, 2000, 4, 48}, {9, 1, 0, 0, 7, 5}};
    return lightmaps;
}

// Two grids, whose probes are all different.
[[nodiscard]] kay::assets::LightProbes testProbes()
{
    kay::assets::LightProbes probes;
    probes.grids = {{{-1.0f, 0.0f, 2.0f}, {1.0f, 3.0f, 4.0f}, {2, 3, 1}, 0, 1.5f},
                    {{5.0f, 0.0f, 2.0f}, {6.0f, 1.0f, 3.0f}, {1, 1, 2}, 6, 0.5f}};
    for (u32 i = 0; i < 8; ++i)
    {
        kay::assets::LightProbe& probe = probes.probes.emplace_back();
        probe.light.fill(static_cast<kay::u16>(0x3C00 + i));
        probe.distances.fill(static_cast<kay::u8>(200 + i));
        probe.isInside = i == 3 ? 1 : 0;
    }
    return probes;
}

[[nodiscard]] kay::assets::ReflectionProbes testReflections()
{
    kay::assets::ReflectionProbes reflections;
    for (u32 i = 0; i < 2; ++i)
    {
        kay::assets::ReflectionProbe& probe = reflections.probes.emplace_back();
        probe.position = Vec3(static_cast<f32>(i), 2.0f, 3.0f);
        probe.center = Vec3(4.0f, 5.0f, static_cast<f32>(i));
        probe.halfSize = Vec3(6.0f, 7.0f, 8.0f);
        probe.rotation = glm::angleAxis(static_cast<f32>(i), glm::normalize(Vec3(1.0f, 2.0f, 3.0f)));
        probe.fade = 0.5f;
        probe.luminance = 30.0f;
        probe.side = kay::assets::kReflectionSides[i];
        probe.image = kay::createGuid();
    }
    return reflections;
}

struct TestFile
{
    CookedKind kind = CookedKind::Scene;
    Bytes bytes;
};

[[nodiscard]] std::vector<TestFile> testFiles()
{
    const SceneAsset scene = testScene();
    return {{CookedKind::Mesh, kay::import::writeCookedMesh(sphereMesh(), kKey)},
            {CookedKind::Image, ktx2Of(smallImage())},
            {CookedKind::Collision, kay::import::writeCookedCollision(testCollision(), kKey)},
            {CookedKind::Level, kay::import::writeCookedLevel(testLevel(), kKey)},
            {CookedKind::Lightmaps, kay::import::writeCookedLightmaps(testLightmaps(), kKey)},
            {CookedKind::LightProbes, kay::import::writeCookedLightProbes(testProbes(), kKey)},
            {CookedKind::Reflections, kay::import::writeCookedReflections(testReflections(), kKey)},
            {CookedKind::Scene, kay::import::writeCookedScene(scene, newGuids(scene.meshes.size()),
                                                              newGuids(scene.images.size()), kKey)}};
}

} // namespace

TEST_CASE("assets::CookedReader: the sections come back, aligned, with the key")
{
    kay::import::CookedWriter writer;
    const std::array<u32, 5> numbers = {1, 2, 3, 4, 5};
    const std::array<char, 3> letters = {'a', 'b', 'c'};
    writer.add<u32>(7, numbers);
    writer.add<char>(9, letters);
    writer.add<u32>(11, {});
    const Bytes file = writer.finish(CookedKind::Mesh, kKey);
    CHECK(file.size() % kay::assets::kCookedAlignment == 0);

    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Mesh, "test");
    REQUIRE(reader.has_value());
    CHECK((reader->key() == kKey));
    CHECK((kay::assets::cookedKey(file, CookedKind::Mesh) == kKey));
    CHECK_FALSE(kay::assets::cookedKey(file, CookedKind::Scene).has_value());
    for (const u32 id : {7u, 9u, 11u})
    {
        REQUIRE(reader->find(id) != nullptr);
        CHECK(reader->find(id)->offset % kay::assets::kCookedAlignment == 0);
    }
    CHECK((reader->records<u32>(7) == std::vector<u32>{1, 2, 3, 4, 5}));
    CHECK((reader->records<char>(9) == std::vector<char>{'a', 'b', 'c'}));
    CHECK((reader->records<u32>(11) == std::vector<u32>{}));
    CHECK(reader->find(8) == nullptr);
    CHECK_FALSE(reader->records<u32>(8).has_value());
    CHECK_FALSE(reader->records<u64>(7).has_value()); // records of another size

    const ExpectedErrors expectedErrors;
    CHECK_FALSE(CookedReader::open(file, CookedKind::Scene, "test").has_value());
}

TEST_CASE("assets::readCookedMesh: the mesh that was written")
{
    const SceneMesh mesh = sphereMesh();
    const Bytes file = kay::import::writeCookedMesh(mesh, kKey);
    CHECK(file.size() < mesh.vertices.size() * sizeof(MeshVertex) + mesh.indices.size() * sizeof(u32));
    const std::optional<SceneMesh> read = kay::assets::readCookedMesh(file, "test");
    REQUIRE(read.has_value());
    CHECK(sameVertices(read->vertices, mesh.vertices));
    CHECK((turned(read->indices) == turned(mesh.indices)));
    checkSameParts(*read, mesh);
    REQUIRE_FALSE(mesh.lightmap.isEmpty());
    CHECK(read->lightmap.width == mesh.lightmap.width);
    CHECK(read->lightmap.height == mesh.lightmap.height);
    CHECK(read->lightmap.texelsPerUnit == mesh.lightmap.texelsPerUnit);
    CHECK((read->lightmap.uvs == mesh.lightmap.uvs));

    // Without a layout the file has nothing of it.
    SceneMesh plain = mesh;
    plain.lightmap = {};
    const Bytes plainFile = kay::import::writeCookedMesh(plain, kKey);
    CHECK(plainFile.size() < file.size());
    const std::optional<SceneMesh> readPlain = kay::assets::readCookedMesh(plainFile, "test");
    REQUIRE(readPlain.has_value());
    CHECK(readPlain->lightmap.isEmpty());
    CHECK(readPlain->lightmap.uvs.empty());

    // A mesh of nothing, as a glTF mesh made of lines becomes.
    const std::optional<SceneMesh> empty =
        kay::assets::readCookedMesh(kay::import::writeCookedMesh(SceneMesh{}, kKey), "test");
    REQUIRE(empty.has_value());
    CHECK(empty->parts.empty());
}

TEST_CASE("assets::readCookedCollision: the shapes that were written")
{
    const kay::assets::CookedCollision collision = testCollision();
    const std::optional<kay::assets::CookedCollision> read =
        kay::assets::readCookedCollision(kay::import::writeCookedCollision(collision, kKey), "test");
    REQUIRE(read.has_value());
    CHECK(read->format == 7);
    CHECK((read->surface == collision.surface));
    CHECK((read->solid == collision.solid));

    const std::optional<kay::assets::CookedCollision> empty =
        kay::assets::readCookedCollision(kay::import::writeCookedCollision({}, kKey), "test");
    REQUIRE(empty.has_value());
    CHECK(empty->surface.empty());
}

TEST_CASE("assets::readCookedLightmaps: the lightmaps that were written, and none that make no sense")
{
    using kay::assets::Lightmaps;
    const Lightmaps lightmaps = testLightmaps();
    const Bytes file = kay::import::writeCookedLightmaps(lightmaps, kKey);
    const std::optional<Lightmaps> read = kay::assets::readCookedLightmaps(file, "test");
    REQUIRE(read.has_value());
    CHECK((*read == lightmaps));
    CHECK_FALSE(read->isEmpty());
    REQUIRE(read->find(5) != nullptr);
    CHECK((*read->find(5) == lightmaps.places[1]));
    CHECK(read->find(1) == nullptr);
    CHECK(read->find(6) == nullptr);
    CHECK(read->find(10) == nullptr);

    const ExpectedErrors expectedErrors;
    const auto isRefused = [](const auto& change)
    {
        Lightmaps changed = testLightmaps();
        change(changed);
        return !kay::assets::readCookedLightmaps(kay::import::writeCookedLightmaps(changed, kKey), "test");
    };
    CHECK_FALSE(isRefused([](Lightmaps&) {}));
    CHECK(isRefused([](Lightmaps& changed) { changed.pages[0].width = 62; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.pages[1].height = 4096; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.pages[1].direction = {}; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.places[1].page = 2; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.places[1].x = 5; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.places[1].y = ~0u; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.places[2].width = 0; }));
    CHECK(isRefused([](Lightmaps& changed) { changed.places[2].node = 5; }));
}

TEST_CASE("assets::readCookedReflections: the probes that were written, and none that makes no sense")
{
    using kay::assets::ReflectionProbes;
    const ReflectionProbes probes = testReflections();
    const std::optional<ReflectionProbes> read =
        kay::assets::readCookedReflections(kay::import::writeCookedReflections(probes, kKey), "test");
    REQUIRE(read.has_value());
    CHECK((*read == probes));
    const auto none =
        kay::assets::readCookedReflections(kay::import::writeCookedReflections({}, kKey), "test");
    REQUIRE(none.has_value());
    CHECK(none->isEmpty());
    CHECK(kay::assets::reflectionLevelCount(512) == 7); // 512, 256, 128, 64, 32, 16, 8
    CHECK(kay::assets::reflectionLevelCount(128) == 5);

    const ExpectedErrors expectedErrors;
    const auto isRefused = [](const auto& change)
    {
        ReflectionProbes changed = testReflections();
        change(changed);
        return !kay::assets::readCookedReflections(kay::import::writeCookedReflections(changed, kKey),
                                                   "test");
    };
    CHECK_FALSE(isRefused([](ReflectionProbes&) {}));
    CHECK(isRefused([](ReflectionProbes& changed) { changed.probes[0].side = 100; }));
    CHECK(isRefused([](ReflectionProbes& changed) { changed.probes[1].halfSize.y = 0.0f; }));
    CHECK(isRefused([](ReflectionProbes& changed) { changed.probes[1].fade = -1.0f; }));
    CHECK(isRefused([](ReflectionProbes& changed)
                    { changed.probes[1].rotation = kay::math::Quat(0.0f, 0.0f, 0.0f, 0.0f); }));
    CHECK(isRefused([](ReflectionProbes& changed)
                    { changed.probes[0].position.x = std::numeric_limits<f32>::quiet_NaN(); }));
    CHECK(isRefused([](ReflectionProbes& changed)
                    { changed.probes.resize(kay::assets::kMaxReflectionProbes + 1, changed.probes[0]); }));
}

TEST_CASE("assets::readCookedLightProbes: the probes that were written, and no grid without its own")
{
    using kay::assets::LightProbes;
    const LightProbes probes = testProbes();
    const std::optional<LightProbes> read =
        kay::assets::readCookedLightProbes(kay::import::writeCookedLightProbes(probes, kKey), "test");
    REQUIRE(read.has_value());
    CHECK((*read == probes));
    CHECK((read->grids[0].positionOf(1, 2, 0) == Vec3(0.5f, 2.5f, 3.0f)));
    const auto none =
        kay::assets::readCookedLightProbes(kay::import::writeCookedLightProbes({}, kKey), "test");
    REQUIRE(none.has_value());
    CHECK(none->isEmpty());

    const ExpectedErrors expectedErrors;
    const auto isRefused = [](const auto& change)
    {
        LightProbes changed = testProbes();
        change(changed);
        return !kay::assets::readCookedLightProbes(kay::import::writeCookedLightProbes(changed, kKey),
                                                   "test");
    };
    CHECK_FALSE(isRefused([](LightProbes&) {}));
    CHECK(isRefused([](LightProbes& changed) { changed.probes.pop_back(); }));
    CHECK(isRefused([](LightProbes& changed) { changed.probes.emplace_back(); }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids.pop_back(); }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids[1].first = 5; }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids[0].counts = {~0u, ~0u, ~0u}; }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids[0].counts = {0, 3, 1}; }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids[0].max.y = 0.0f; }));
    CHECK(isRefused([](LightProbes& changed) { changed.grids[0].range = 0.0f; }));
    CHECK(isRefused([](LightProbes& changed)
                    { changed.grids[0].min.x = std::numeric_limits<f32>::quiet_NaN(); }));
}

TEST_CASE("assets::LightProbe: a light that the format does not hold keeps its color")
{
    kay::math::SphericalHarmonics light;
    light.coefficients[0] = Vec3(200.0f, 100.0f, 1.0f);
    light.coefficients[4] = Vec3(-20.0f, 0.5f, 0.0f);
    kay::assets::LightProbe probe;
    probe.setIlluminance(light);
    CHECK((probe.illuminance() == light));
    light *= 1000.0f;
    probe.setIlluminance(light);
    const kay::math::SphericalHarmonics less = probe.illuminance();
    CHECK(less.coefficients[0].x == 65504.0f);
    CHECK(less.coefficients[0].y == doctest::Approx(32752.0f).epsilon(0.001));
    CHECK(less.coefficients[4].x == doctest::Approx(-6550.4f).epsilon(0.001));
}

TEST_CASE("assets::readKtx2: the image that was written, in every format")
{
    struct Format
    {
        PixelFormat format = PixelFormat::Rgba8;
        ColorSpace colorSpace = ColorSpace::Linear;
    };
    for (const Format& format :
         {Format{PixelFormat::Rgba8, ColorSpace::Srgb}, Format{PixelFormat::Rgba8, ColorSpace::Linear},
          Format{PixelFormat::Bc4, ColorSpace::Linear}, Format{PixelFormat::Bc5, ColorSpace::Linear},
          Format{PixelFormat::Bc6h, ColorSpace::Linear}, Format{PixelFormat::Bc7, ColorSpace::Linear},
          Format{PixelFormat::Bc7, ColorSpace::Srgb}})
    {
        CAPTURE(kay::assets::toString(format.format));
        CAPTURE(static_cast<u32>(format.colorSpace));
        Image image;
        image.width = 13;
        image.height = 70;
        image.format = format.format;
        image.colorSpace = format.colorSpace;
        image.levels = kay::assets::imageLevels(image.format, 13, 70, kay::assets::mipLevelCount(13, 70));
        REQUIRE(image.levels.size() == 7);
        image.pixels.resize(static_cast<usize>(image.levels.back().offset + image.levels.back().size));
        for (usize i = 0; i < image.pixels.size(); ++i)
        {
            image.pixels[i] = static_cast<std::byte>(i * 7);
        }
        const Bytes file = ktx2Of(image);

        const std::optional<Image> read = kay::assets::readKtx2(file, "test");
        REQUIRE(read.has_value());
        CHECK(read->width == 13);
        CHECK(read->height == 70);
        CHECK((read->format == image.format));
        CHECK((read->colorSpace == image.colorSpace));
        REQUIRE(read->levels.size() == image.levels.size());
        CHECK((read->pixels == image.pixels));

        // Smaller than asked: the levels from the first that fits, and at least one.
        const std::array<std::array<u32, 3>, 6> limits = {
            {{100, 0, 7}, {70, 0, 7}, {69, 1, 6}, {8, 3, 4}, {1, 6, 1}, {0, 6, 1}}};
        for (const auto& [limit, first, levels] : limits)
        {
            CAPTURE(limit);
            const std::optional<Image> small = kay::assets::readKtx2(file, "test", limit);
            REQUIRE(small.has_value());
            CHECK(small->width == image.levels[first].width);
            CHECK(small->height == image.levels[first].height);
            REQUIRE(small->levels.size() == levels);
            for (u32 level = 0; level < levels; ++level)
            {
                CHECK(std::ranges::equal(std::as_const(*small).levelPixels(level),
                                         std::as_const(image).levelPixels(first + level)));
            }
        }

        // From the start of the file alone, each level and the smaller ones.
        const std::span<const std::byte> begin =
            std::span(file).first(std::min<usize>(file.size(), kay::assets::kCookedKeyBytes));
        const std::optional<kay::assets::Ktx2Layout> layout = kay::assets::readKtx2Layout(begin, "test");
        REQUIRE(layout.has_value());
        CHECK(layout->width == 13);
        CHECK(layout->height == 70);
        CHECK((layout->format == image.format));
        CHECK((layout->colorSpace == image.colorSpace));
        REQUIRE(layout->ends.size() == image.levels.size());
        CHECK(layout->ends.front() == file.size());
        for (u32 level = 0; level < image.levels.size(); ++level)
        {
            CAPTURE(level);
            const std::span<const std::byte> enough =
                std::span(file).first(static_cast<usize>(layout->ends[level]));
            const std::optional<Image> levels = kay::assets::readKtx2Levels(enough, "test", level);
            REQUIRE(levels.has_value());
            CHECK(levels->width == image.levels[level].width);
            CHECK(levels->levels.size() == image.levels.size() - level);
            CHECK(std::ranges::equal(levels->pixels,
                                     std::span(image.pixels).subspan(image.levels[level].offset)));
            const ExpectedErrors expectedErrors;
            CHECK_FALSE(
                kay::assets::readKtx2Levels(enough.first(enough.size() - 1), "test", level).has_value());
        }

        // What it was made from is in its first bytes.
        const std::span<const std::byte> start =
            std::span(file).first(std::min<usize>(file.size(), kay::assets::kCookedKeyBytes));
        CHECK((kay::assets::ktx2Key(start) == kKey));
        CHECK((kay::assets::cookedKey(start, CookedKind::Image) == kKey));
        CHECK_FALSE(kay::assets::cookedKey(start, CookedKind::Mesh).has_value());
        CHECK_FALSE(kay::assets::ktx2Key(start.first(100)).has_value());
    }
    // The longest table of levels leaves the key there too.
    Image line;
    line.width = 16384;
    line.height = 1;
    line.format = PixelFormat::Bc7;
    line.levels = kay::assets::imageLevels(line.format, 16384, 1, 15);
    line.pixels.resize(static_cast<usize>(line.levels.back().offset + line.levels.back().size));
    const Bytes file = ktx2Of(line);
    CHECK((kay::assets::ktx2Key(
               std::span(file).first(std::min<usize>(file.size(), kay::assets::kCookedKeyBytes))) == kKey));
}

TEST_CASE("assets::readKtx2Levels: a start that is not one of an image")
{
    const Bytes file = ktx2Of(smallImage());
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::assets::readKtx2Levels(file, "test", 4).has_value()); // it has four
    CHECK_FALSE(kay::assets::readKtx2Layout(std::span(file).first(50), "test").has_value());
    CHECK_FALSE(kay::assets::readKtx2Layout(std::span(file).first(100), "test").has_value());
    // A change in every byte of the header and of the table: refused, or read without going outside.
    for (usize i = 0; i < sizeof(kay::assets::Ktx2Header) + 4 * sizeof(kay::assets::Ktx2Level); ++i)
    {
        Bytes damaged = file;
        damaged[i] = ~damaged[i];
        static_cast<void>(kay::assets::readKtx2Layout(damaged, "test"));
        for (u32 level = 0; level < 4; ++level)
        {
            static_cast<void>(kay::assets::readKtx2Levels(damaged, "test", level));
        }
    }
}

TEST_CASE("assets::loadCookedScene: the same scene as the glTF file")
{
    SceneAsset scene = testScene();
    for (SceneMesh& mesh : scene.meshes)
    {
        kay::import::optimizeMesh(mesh);
    }
    // What a glTF file does not say, and the cooker adds.
    scene.nodes[0].mass = 2.5f;
    scene.materials[0].surface = "wood";
    const std::vector<Guid> meshes = newGuids(scene.meshes.size());
    const std::vector<Guid> images = newGuids(scene.images.size());
    const Guid guid = kay::createGuid();

    const ScratchDirectory scratch;
    const auto save = [&scratch](const Guid& name, CookedKind kind, const Bytes& bytes)
    {
        REQUIRE(kay::writeBinaryFile(scratch.path() / kay::assets::cookedFileName(name, kind), bytes));
    };
    save(guid, CookedKind::Scene, kay::import::writeCookedScene(scene, meshes, images, kKey));
    for (usize i = 0; i < meshes.size(); ++i)
    {
        save(meshes[i], CookedKind::Mesh, kay::import::writeCookedMesh(scene.meshes[i], kKey));
    }
    for (usize i = 0; i < images.size(); ++i)
    {
        save(images[i], CookedKind::Image, ktx2Of(scene.images[i].image));
    }
    kay::io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path()));

    kay::JobSystemDesc jobsDesc;
    jobsDesc.threadCount = 4;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    REQUIRE(jobs.has_value());
    for (kay::JobSystem* const threads : {static_cast<kay::JobSystem*>(nullptr), &*jobs})
    {
        const std::optional<SceneAsset> read =
            kay::assets::loadCookedScene(files, "content:/", guid, threads);
        REQUIRE(read.has_value());

        REQUIRE(read->nodes.size() == scene.nodes.size());
        for (usize i = 0; i < scene.nodes.size(); ++i)
        {
            CAPTURE(i);
            CHECK(read->nodes[i].name == scene.nodes[i].name);
            CHECK(read->nodes[i].parent == scene.nodes[i].parent);
            CHECK(read->nodes[i].mesh == scene.nodes[i].mesh);
            CHECK(read->nodes[i].light == scene.nodes[i].light);
            CHECK((read->nodes[i].localTransform == scene.nodes[i].localTransform));
            CHECK((read->nodes[i].worldTransform == scene.nodes[i].worldTransform));
            CHECK(read->nodes[i].mass == scene.nodes[i].mass);
        }
        CHECK((read->cells == scene.cells));
        CHECK((read->portals == scene.portals));
        REQUIRE(read->meshes.size() == scene.meshes.size());
        for (usize i = 0; i < scene.meshes.size(); ++i)
        {
            CAPTURE(i);
            CHECK(read->meshes[i].name == scene.meshes[i].name);
            CHECK(sameVertices(read->meshes[i].vertices, scene.meshes[i].vertices));
            CHECK((turned(read->meshes[i].indices) == turned(scene.meshes[i].indices)));
            checkSameParts(read->meshes[i], scene.meshes[i]);
        }
        REQUIRE(read->materials.size() == scene.materials.size());
        for (usize i = 0; i < scene.materials.size(); ++i)
        {
            CAPTURE(i);
            const kay::assets::Material& a = read->materials[i];
            const kay::assets::Material& b = scene.materials[i];
            CHECK(a.name == b.name);
            CHECK((a.baseColorFactor == b.baseColorFactor));
            CHECK(a.surface == b.surface);
            CHECK(a.baseColorTexture == b.baseColorTexture);
            CHECK(a.metallicFactor == b.metallicFactor);
            CHECK(a.roughnessFactor == b.roughnessFactor);
            CHECK(a.metallicRoughnessTexture == b.metallicRoughnessTexture);
            CHECK(a.normalTexture == b.normalTexture);
            CHECK(a.normalScale == b.normalScale);
            CHECK(a.occlusionTexture == b.occlusionTexture);
            CHECK(a.occlusionStrength == b.occlusionStrength);
            CHECK((a.emissiveFactor == b.emissiveFactor));
            CHECK(a.emissiveStrength == b.emissiveStrength);
            CHECK(a.emissiveTexture == b.emissiveTexture);
            CHECK((a.alphaMode == b.alphaMode));
            CHECK(a.alphaCutoff == b.alphaCutoff);
            CHECK(a.doubleSided == b.doubleSided);
        }
        REQUIRE(read->images.size() == scene.images.size());
        for (usize i = 0; i < scene.images.size(); ++i)
        {
            CAPTURE(i);
            CHECK(read->images[i].name == scene.images[i].name);
            CHECK((read->images[i].image.colorSpace == scene.images[i].image.colorSpace));
            CHECK((read->images[i].image.pixels == scene.images[i].image.pixels));
        }
        REQUIRE(read->lights.size() == scene.lights.size());
        for (usize i = 0; i < scene.lights.size(); ++i)
        {
            CAPTURE(i);
            const kay::assets::Light& a = read->lights[i];
            const kay::assets::Light& b = scene.lights[i];
            CHECK(a.name == b.name);
            CHECK((a.type == b.type));
            CHECK((a.color == b.color));
            CHECK(a.intensity == b.intensity);
            CHECK(a.range == b.range);
            CHECK(a.innerConeAngle == b.innerConeAngle);
            CHECK(a.outerConeAngle == b.outerConeAngle);
            CHECK(a.castsShadow == b.castsShadow);
        }
    }

    // A piece at a time: first the scene without what is heavy, then the same meshes and images.
    const std::optional<kay::assets::CookedScene> opened =
        kay::assets::openCookedScene(files, "content:/", guid);
    REQUIRE(opened.has_value());
    REQUIRE(opened->asset.meshes.size() == scene.meshes.size());
    for (usize i = 0; i < scene.meshes.size(); ++i)
    {
        CAPTURE(i);
        CHECK(opened->asset.meshes[i].name == scene.meshes[i].name);
        CHECK((opened->asset.meshes[i].bounds == scene.meshes[i].bounds));
        CHECK(opened->asset.meshes[i].vertices.empty());
    }
    CHECK(opened->asset.nodes.size() == scene.nodes.size());
    CHECK(opened->asset.materials.size() == scene.materials.size());
    struct Received
    {
        std::vector<std::shared_ptr<const SceneMesh>> meshes;
        std::vector<std::shared_ptr<const kay::assets::SceneImage>> images;
        u32 calls = 0;
    };
    const auto stream = [&](u32 maxImageSize)
    {
        Received received;
        received.meshes.resize(meshes.size());
        received.images.resize(images.size());
        kay::io::AsyncReader reader(files, *jobs);
        kay::assets::streamCookedScene(reader, "content:/", *opened,
                                       {[&](u32 index, std::shared_ptr<const SceneMesh> mesh)
                                        {
                                            ++received.calls;
                                            received.meshes.at(index) = std::move(mesh);
                                        },
                                        [&](u32 index, std::shared_ptr<const kay::assets::SceneImage> image)
                                        {
                                            ++received.calls;
                                            received.images.at(index) = std::move(image);
                                        }},
                                       maxImageSize);
        reader.waitForAll();
        return received;
    };
    const Received streamed = stream(kay::assets::kAnyImageSize);
    CHECK(streamed.calls == meshes.size() + images.size());
    for (usize i = 0; i < meshes.size(); ++i)
    {
        CAPTURE(i);
        REQUIRE(streamed.meshes[i] != nullptr);
        CHECK(streamed.meshes[i]->name == scene.meshes[i].name);
        CHECK(sameVertices(streamed.meshes[i]->vertices, scene.meshes[i].vertices));
        checkSameParts(*streamed.meshes[i], scene.meshes[i]);
    }
    for (usize i = 0; i < images.size(); ++i)
    {
        CAPTURE(i);
        REQUIRE(streamed.images[i] != nullptr);
        CHECK(streamed.images[i]->name == scene.images[i].name);
        CHECK((streamed.images[i]->image.pixels == scene.images[i].image.pixels));
    }
    CHECK(stream(4).images[1]->image.width == 4);

    // Without the largest levels of its images: the second one is 16 x 8.
    const std::optional<SceneAsset> small = kay::assets::loadCookedScene(files, "content:/", guid, &*jobs, 4);
    REQUIRE(small.has_value());
    REQUIRE(small->images.size() == scene.images.size());
    CHECK(small->images[0].image.width == scene.images[0].image.width);
    CHECK(small->images[1].image.width == 4);
    CHECK(small->images[1].image.height == 2);
    CHECK(small->images[1].image.levels.size() == 3);
    const std::optional<Image> image = kay::assets::loadCookedImage(files, "content:/", images[1], 4);
    REQUIRE(image.has_value());
    CHECK((image->pixels == small->images[1].image.pixels));

    // One file missing, and there is no scene.
    std::error_code error;
    REQUIRE(std::filesystem::remove(
        scratch.path() / kay::assets::cookedFileName(images[0], CookedKind::Image), error));
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::assets::loadCookedScene(files, "content:/", guid, &*jobs).has_value());
    // The others arrive all the same.
    const Received incomplete = stream(kay::assets::kAnyImageSize);
    CHECK(incomplete.calls == meshes.size() + images.size());
    CHECK(incomplete.images[0] == nullptr);
    CHECK(incomplete.images[1] != nullptr);
    CHECK(incomplete.meshes[0] != nullptr);

    // A mesh made for a scene with more materials.
    SceneMesh stray = scene.meshes[0];
    stray.parts[0].material = static_cast<u32>(scene.materials.size());
    save(meshes[0], CookedKind::Mesh, kay::import::writeCookedMesh(stray, kKey));
    CHECK(stream(kay::assets::kAnyImageSize).meshes[0] == nullptr);
}

TEST_CASE("assets: a cooked file cut short or changed is refused")
{
    const ExpectedErrors expectedErrors;
    for (const TestFile& file : testFiles())
    {
        CAPTURE(kay::assets::toString(file.kind));
        REQUIRE(read(file.kind, file.bytes));
        const usize step = file.bytes.size() / 200 + 1;
        for (usize size = 0; size < file.bytes.size(); size += size < 256 ? 1 : step)
        {
            CAPTURE(size);
            CHECK_FALSE(read(file.kind, Bytes(file.bytes.begin(),
                                              file.bytes.begin() + static_cast<std::ptrdiff_t>(size))));
        }
        for (usize at = 0; at < file.bytes.size(); at += at < 256 ? 1 : step)
        {
            CAPTURE(at);
            Bytes changed = file.bytes;
            changed[at] ^= std::byte{0x10};
            CHECK_FALSE(read(file.kind, changed));
        }
        Bytes longer = file.bytes;
        longer.push_back(std::byte{0});
        CHECK_FALSE(read(file.kind, longer));
    }
}

TEST_CASE("assets: a cooked file that says false things of itself does no harm")
{
    // Random changes signed again, so that the hash does not stop them: some files are refused, and the
    // others give something that makes sense. Reading outside the file would be a crash, or a report of the
    // sanitizers.
    const ExpectedErrors expectedErrors;
    std::mt19937 random(12345); // the same changes at every run
    for (const TestFile& file : testFiles())
    {
        CAPTURE(kay::assets::toString(file.kind));
        // The header and the table are few bytes and decide everything: half of the changes go there.
        const usize tableEnd = std::min<usize>(file.bytes.size(), 64 + 10 * 32);
        u32 refused = 0;
        constexpr u32 kTries = 3000;
        for (u32 i = 0; i < kTries; ++i)
        {
            Bytes changed = file.bytes;
            const usize changes = 1 + random() % 3;
            for (usize change = 0; change < changes; ++change)
            {
                const usize at = random() % 2 == 0 ? random() % tableEnd : random() % changed.size();
                changed[at] = static_cast<std::byte>(random());
            }
            if (random() % 8 == 0)
            {
                changed.resize(random() % changed.size());
            }
            sign(file.kind, changed);
            if (!read(file.kind, changed))
            {
                ++refused;
            }
            else if (file.kind == CookedKind::Mesh)
            {
                const std::optional<SceneMesh> mesh = kay::assets::readCookedMesh(changed, "test");
                REQUIRE(mesh.has_value());
                REQUIRE(std::ranges::all_of(mesh->indices,
                                            [&mesh](u32 index) { return index < mesh->vertices.size(); }));
                const kay::assets::LightmapLayout& layout = mesh->lightmap;
                REQUIRE(layout.uvs.size() == (layout.isEmpty() ? 0 : mesh->vertices.size()));
                REQUIRE(std::max(layout.width, layout.height) <= kay::assets::kMaxLightmapSide);
            }
            else if (file.kind == CookedKind::Image)
            {
                const std::optional<Image> image = kay::assets::readKtx2(changed, "test");
                REQUIRE(image.has_value());
                REQUIRE_FALSE(image->levels.empty());
                REQUIRE(image->levels.back().offset + image->levels.back().size == image->pixels.size());
            }
            else if (file.kind == CookedKind::Scene)
            {
                const std::optional<kay::assets::CookedScene> scene =
                    kay::assets::readCookedScene(changed, "test");
                REQUIRE(scene.has_value());
                const usize cells = scene->asset.cells.size();
                REQUIRE(std::ranges::all_of(scene->asset.portals,
                                            [cells](const kay::assets::Portal& portal)
                                            {
                                                return std::max(portal.cells[0], portal.cells[1]) < cells &&
                                                       portal.corners.size() >= 3;
                                            }));
            }
        }
        CHECK(refused > kTries / 4);
    }
}

TEST_CASE("assets::CookedIndex: written, read back and searched")
{
    using kay::assets::CookedIndex;
    using kay::assets::CookedSource;
    CookedSource room;
    room.path = "scenes/room.gltf";
    room.guid = kay::createGuid();
    room.key = kKey;
    room.dependencies = {"scenes/room.bin", "textures/wall.png"};
    room.files = {{room.guid, CookedKind::Scene, 1234}, {kay::createGuid(), CookedKind::Mesh, 5678}};
    CookedSource image;
    image.path = "images/a.png";
    image.guid = kay::createGuid();
    image.kind = CookedKind::Image;
    image.files = {{image.guid, CookedKind::Image, 99}};

    CookedIndex index;
    index.setSources({room, image});
    CHECK(index.sources().front().path == "images/a.png"); // in the order of the paths
    REQUIRE(index.find("scenes/room.gltf") != nullptr);
    CHECK((*index.find("scenes/room.gltf") == room));
    CHECK(index.find("scenes/room") == nullptr);
    CHECK(index.find("zzz") == nullptr);

    const ScratchDirectory scratch;
    kay::io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path(), kay::io::MountAccess::ReadWrite));
    CHECK_FALSE(CookedIndex::load(files, "content:/.cooked").has_value()); // not there: nothing in the log
    const std::optional<std::string> text = index.toJson().toText();
    REQUIRE(text.has_value());
    REQUIRE(files.writeTextAtomic("content:/.cooked/index.json", *text));
    const std::optional<CookedIndex> loaded = CookedIndex::load(files, "content:/.cooked");
    REQUIRE(loaded.has_value());
    CHECK((loaded->sources() == index.sources()));

    const ExpectedErrors expectedErrors;
    for (const char* const wrong :
         {"[]", "{}", R"({"version": 2, "sources": []})", R"({"version": 1, "sources": [{}]})",
          R"({"version": 1, "sources": [{"path": "a", "guid": "12", "kind": "scene", "key": ""}]})"})
    {
        CAPTURE(wrong);
        const std::optional<kay::io::Json> json = kay::io::Json::parse(wrong, "test");
        REQUIRE(json.has_value());
        CHECK_FALSE(CookedIndex::fromJson(*json, "test").has_value());
    }
}
