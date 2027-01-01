// SPDX-License-Identifier: MIT
// The file where kay-bake leaves the lightmaps of a level, and the hash that tells the meshes they are good
// for.
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/LightmapFile.h"

using kay::Hash128;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::assets::PixelFormat;
using kay::assets::SceneMesh;
using kay::import::BakedLightmaps;
using kay::import::lightmapLayoutHash;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

namespace
{

// The KTX2 file of an image full of `value`, which is not an image of anything.
[[nodiscard]] std::vector<std::byte> testImage(PixelFormat format, u32 width, u32 height, u32 value,
                                               u32 levels = 1)
{
    kay::assets::Image image;
    image.width = width;
    image.height = height;
    image.format = format;
    image.colorSpace = kay::assets::ColorSpace::Linear;
    image.levels = kay::assets::imageLevels(format, width, height, levels);
    image.pixels.assign(image.levels.back().offset + image.levels.back().size, static_cast<std::byte>(value));
    const auto file = kay::import::writeKtx2(image, {1, value});
    REQUIRE(file.has_value());
    return *file;
}

[[nodiscard]] BakedLightmaps testLightmaps()
{
    BakedLightmaps lightmaps;
    lightmaps.key = {0x0123456789ABCDEFu, 0xFEDCBA9876543210u};
    lightmaps.pages.push_back(
        {64, 32, testImage(PixelFormat::Bc6h, 64, 32, 7), testImage(PixelFormat::Bc7, 64, 32, 8)});
    lightmaps.pages.push_back(
        {16, 128, testImage(PixelFormat::Bc6h, 16, 128, 9), testImage(PixelFormat::Bc7, 16, 128, 10)});
    lightmaps.places.push_back({{3, 0, 4, 8, 60, 24}, {5, 6}});
    lightmaps.places.push_back({{12, 1, 0, 0, 13, 127}, {7, 8}});
    lightmaps.probes.grids.push_back({{-1.0f, 0.0f, 2.0f}, {1.0f, 3.0f, 4.0f}, {2, 3, 1}, 0, 1.5f});
    for (u32 i = 0; i < 6; ++i)
    {
        lightmaps.probes.probes.emplace_back().light.fill(static_cast<u16>(0x3C00 + i));
    }
    for (u32 i = 0; i < 2; ++i)
    {
        kay::import::BakedReflection& reflection = lightmaps.reflections.emplace_back();
        reflection.probe.position = {static_cast<float>(i), 1.0f, 2.0f};
        reflection.probe.halfSize = {3.0f, 2.0f, 4.0f};
        reflection.probe.side = 128;
        reflection.image = testImage(PixelFormat::Bc6h, 128, 768, 20 + i, 5);
    }
    return lightmaps;
}

// A strip of four triangles, with its layout.
[[nodiscard]] SceneMesh testMesh()
{
    SceneMesh mesh;
    for (u32 i = 0; i < 6; ++i)
    {
        kay::assets::MeshVertex& vertex = mesh.vertices.emplace_back();
        vertex.position = {static_cast<float>(i / 2), static_cast<float>(i % 2), 0.0f};
        mesh.lightmap.uvs.push_back({static_cast<u16>(1000 * i), static_cast<u16>(500 * (i % 2))});
    }
    mesh.lightmap.width = 32;
    mesh.lightmap.height = 16;
    mesh.indices = {0, 2, 1, 1, 2, 3, 2, 4, 3, 3, 4, 5};
    for (u32 first : {0u, 6u})
    {
        kay::assets::MeshPart& part = mesh.parts.emplace_back();
        part.firstIndex = first;
        part.indexCount = 6;
    }
    return mesh;
}

} // namespace

TEST_CASE("import::writeLightmapFile: what is read back is what was written")
{
    CHECK(kay::import::lightmapFilePath("levels/room.level.json") == "levels/room.lightmaps");

    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "room.lightmaps";
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    REQUIRE(jobs.has_value());
    const BakedLightmaps lightmaps = testLightmaps();
    REQUIRE(kay::import::writeLightmapFile(path, lightmaps, *jobs));
    CHECK((kay::import::readLightmapFileKey(path) == lightmaps.key));
    const std::optional<BakedLightmaps> read = kay::import::readLightmapFile(path);
    REQUIRE(read.has_value());
    CHECK((read->key == lightmaps.key));
    REQUIRE(read->pages.size() == 2);
    REQUIRE(read->places.size() == 2);
    for (usize i = 0; i < 2; ++i)
    {
        CAPTURE(i);
        CHECK(read->pages[i].width == lightmaps.pages[i].width);
        CHECK(read->pages[i].height == lightmaps.pages[i].height);
        CHECK((read->pages[i].light == lightmaps.pages[i].light));
        CHECK((read->pages[i].direction == lightmaps.pages[i].direction));
        CHECK((read->places[i].place == lightmaps.places[i].place));
        CHECK((read->places[i].layout == lightmaps.places[i].layout));
    }
    CHECK((read->probes == lightmaps.probes));
    REQUIRE(read->reflections.size() == 2);
    for (usize i = 0; i < 2; ++i)
    {
        CHECK((read->reflections[i].probe == lightmaps.reflections[i].probe));
        CHECK((read->reflections[i].image == lightmaps.reflections[i].image));
    }
}

TEST_CASE("import::readLightmapFile: a file that is damaged or that makes no sense is refused")
{
    const ScratchDirectory scratch;
    const std::filesystem::path path = scratch.path() / "room.lightmaps";
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    REQUIRE(jobs.has_value());
    const ExpectedErrors expectedErrors;
    CHECK_FALSE(kay::import::readLightmapFile(path).has_value());
    CHECK_FALSE(kay::import::readLightmapFileKey(path).has_value());

    const auto isRefused = [&](const auto& change)
    {
        BakedLightmaps lightmaps = testLightmaps();
        change(lightmaps);
        REQUIRE(kay::import::writeLightmapFile(path, lightmaps, *jobs));
        return !kay::import::readLightmapFile(path).has_value();
    };
    CHECK_FALSE(isRefused([](BakedLightmaps&) {}));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.reflections[1].probe.side = 256; }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.reflections[0].image.clear(); }));
    // An image that is another one: of another size, in another format, or not one at all.
    CHECK(isRefused([](BakedLightmaps& changed) { changed.pages[0].width = 128; }));
    CHECK(isRefused(
        [](BakedLightmaps& changed)
        {
            std::swap(changed.pages[0], changed.pages[1]);
            changed.pages[0].light = changed.pages[1].light;
        }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.pages[1].direction = changed.pages[1].light; }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.pages[1].light.resize(40); }));
    // A place outside the pages, and two for an object.
    CHECK(isRefused([](BakedLightmaps& changed) { changed.places[0].place.page = 2; }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.places[0].place.x = 5; }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.places[1].place.node = 3; }));
    CHECK(isRefused([](BakedLightmaps& changed) { changed.probes.probes.pop_back(); }));

    // Cut short.
    REQUIRE_FALSE(isRefused([](BakedLightmaps&) {}));
    std::optional<std::vector<std::byte>> bytes = kay::readBinaryFile(path);
    REQUIRE(bytes.has_value());
    bytes->resize(bytes->size() / 2);
    REQUIRE(kay::writeBinaryFile(path, *bytes));
    CHECK_FALSE(kay::import::readLightmapFile(path).has_value());
}

TEST_CASE("import::lightmapLayoutHash: the same for the same surface in the same place, in any order")
{
    const SceneMesh mesh = testMesh();
    const Hash128 hash = lightmapLayoutHash(mesh);

    // The vertices from the last, the parts one in the place of the other, the triangles from another corner,
    // and a level of detail.
    SceneMesh shuffled = mesh;
    std::ranges::reverse(shuffled.vertices);
    std::ranges::reverse(shuffled.lightmap.uvs);
    shuffled.indices = {2, 4, 3, 4, 5, 3, 2, 1, 0, 3, 1, 2};
    for (u32& index : shuffled.indices)
    {
        index = 5 - index;
    }
    shuffled.indices.insert(shuffled.indices.end(), {0, 1, 5});
    shuffled.parts[0].lodCount = 1;
    shuffled.parts[0].lods[0] = {12, 3, 0.5f};
    shuffled.vertices[2].normal = {1.0f, 0.0f, 0.0f};
    CHECK((lightmapLayoutHash(shuffled) == hash));

    const auto changedHash = [&mesh](const auto& change)
    {
        SceneMesh changed = mesh;
        change(changed);
        return lightmapLayoutHash(changed);
    };
    CHECK((changedHash([](SceneMesh& changed) { changed.lightmap.uvs[4][1] += 1; }) != hash));
    CHECK((changedHash([](SceneMesh& changed) { changed.lightmap.width += 1; }) != hash));
    CHECK((changedHash([](SceneMesh& changed) { changed.vertices[5].position[2] = 0.001f; }) != hash));
    CHECK((changedHash([](SceneMesh& changed) { changed.indices[11] = 2; }) != hash));
    CHECK((changedHash([](SceneMesh& changed) { changed.parts.pop_back(); }) != hash));
    CHECK((changedHash([](SceneMesh& changed) { changed.lightmap = {}; }) != hash));
}
