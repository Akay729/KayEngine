// SPDX-License-Identifier: MIT
// kay-cook (tools/cook/src/Cooker.h, compiled into the tests): what it makes of a content folder, and what it
// does not make again.
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AssetMeta.h"
#include "ContentFixture.h"
#include "Cooker.h"
#include "LevelImporter.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "audio/AudioFixture.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/ImageFile.h"
#include "kay/import/Ktx2Writer.h"
#include "kay/import/LightmapFile.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

namespace
{

using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::AlphaMode;
using kay::assets::ColorSpace;
using kay::assets::CookedFileEntry;
using kay::assets::CookedIndex;
using kay::assets::CookedKind;
using kay::assets::CookedSource;
using kay::assets::PixelFormat;
using kay::assets::SceneAsset;
using kay::cook::CookReport;
using kay::tests::Content;
using kay::tests::ExpectedErrors;
using kay::tests::importTestLevel;
using kay::tests::kLevelPath;
using kay::tests::saveLevel;
using kay::tests::sourceLevel;

[[nodiscard]] std::vector<std::string> pathsOf(const CookedIndex& index)
{
    std::vector<std::string> paths;
    for (const CookedSource& source : index.sources())
    {
        paths.push_back(source.path);
    }
    return paths;
}

using Paths = std::vector<std::string>;

// Lightmaps for every object of a cooked level that gets one, all in the corner of a black page.
[[nodiscard]] kay::import::BakedLightmaps testLightmaps(const Content& content,
                                                        const kay::scene::Level& level)
{
    kay::import::BakedLightmaps lightmaps;
    const std::vector<bool> lit = kay::scene::lightmapNodes(level);
    u32 side = 4;
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        if (!lit[i])
        {
            continue;
        }
        const std::string path =
            "content:/.cooked/" + kay::assets::cookedFileName(level.nodes[i].mesh, CookedKind::Mesh);
        const auto bytes = content.files().readFile(path);
        REQUIRE(bytes.has_value());
        const auto mesh = kay::assets::readCookedMesh(*bytes, path);
        REQUIRE(mesh.has_value());
        const u32 width = mesh->lightmap.width;
        const u32 height = mesh->lightmap.height;
        lightmaps.places.push_back(
            {{level.nodes[i].id, 0, 0, 0, width, height}, kay::import::lightmapLayoutHash(*mesh)});
        side = std::max({side, (width + 3) / 4 * 4, (height + 3) / 4 * 4});
    }
    std::ranges::sort(lightmaps.places, {},
                      [](const kay::import::BakedPlace& baked) { return baked.place.node; });
    const auto blackPage = [side](PixelFormat format)
    {
        kay::assets::Image image;
        image.width = side;
        image.height = side;
        image.format = format;
        image.colorSpace = ColorSpace::Linear;
        image.levels = kay::assets::imageLevels(format, side, side, 1);
        image.pixels.resize(image.levels[0].size);
        const auto file = kay::import::writeKtx2(image, kay::hash128(image.pixels));
        REQUIRE(file.has_value());
        return *file;
    };
    lightmaps.pages.push_back({side, side, blackPage(PixelFormat::Bc6h), blackPage(PixelFormat::Bc7)});
    return lightmaps;
}

} // namespace

TEST_CASE("cook::cookContent: scenes, the images that no scene uses, and nothing else")
{
    const Content content;
    content.write("scenes/scene.lights.gltf", "{ the lights that the sandbox saves }");
    content.write("notes.txt", "not an asset");
    const CookReport report = content.cook();
    CHECK(report.cooked == 2);
    CHECK(report.upToDate == 0);
    CHECK(report.failed == 0);
    CHECK(report.filesRemoved == 0);

    const CookedIndex index = content.index();
    CHECK(pathsOf(index) == Paths{"scenes/scene.gltf", "textures/alone.png"});
    const CookedSource* const scene = index.find("scenes/scene.gltf");
    REQUIRE(scene != nullptr);
    CHECK((scene->kind == CookedKind::Scene));
    CHECK(scene->dependencies == Paths{"scenes/orange_16x8.jpg", "scenes/rgba_2x2.png", "scenes/scene.bin"});
    usize files = 0;
    u64 bytes = 0;
    for (const CookedSource& source : index.sources())
    {
        CHECK(source.files.at(0).guid == source.guid);
        for (const CookedFileEntry& file : source.files)
        {
            const auto info =
                content.files().info("content:/.cooked/" + kay::assets::cookedFileName(file.guid, file.kind));
            REQUIRE(info.has_value());
            CHECK(info->size == file.bytes);
            bytes += file.bytes;
            ++files;
        }
    }
    CHECK(files == content.cookedFiles().size());
    CHECK(files == report.filesWritten);
    CHECK(bytes == report.totalBytes);

    // Every source has its .meta, with the Guid that the index gives; the parts of a scene do not.
    const std::optional<kay::cook::AssetMeta> meta =
        kay::cook::loadOrCreateMeta(content.files(), "content:/scenes/scene.gltf", CookedKind::Scene);
    REQUIRE(meta.has_value());
    CHECK((meta->guid == scene->guid));
    CHECK(content.files().info("content:/textures/alone.png.meta").has_value());
    CHECK_FALSE(content.files().info("content:/scenes/rgba_2x2.png.meta").has_value());
    CHECK_FALSE(content.files().info("content:/scenes/scene.lights.gltf.meta").has_value());
}

TEST_CASE("cook::cookContent: a cooked scene is the one of the glTF file")
{
    const Content content;
    // Not compressed, so that the first level of the images has the same pixels: the cooker makes the others
    // in its own way (tests/import/TextureBuilderTests.cpp).
    REQUIRE(content.cook().failed == 0);
    for (const std::string_view path : {"scenes/scene.gltf", "textures/alone.png"})
    {
        content.set(path, "\"compressTextures\": true", "\"compressTextures\": false");
    }
    REQUIRE(content.cook().cooked == 2);
    const CookedIndex index = content.index();
    const CookedSource* const source = index.find("scenes/scene.gltf");
    REQUIRE(source != nullptr);
    const ExpectedErrors expectedErrors;
    const std::optional<SceneAsset> cooked =
        kay::assets::loadCookedScene(content.files(), "content:/.cooked", source->guid);
    const std::optional<SceneAsset> gltf = kay::import::loadGltf(content.folder() / "scenes" / "scene.gltf");
    REQUIRE(cooked.has_value());
    REQUIRE(gltf.has_value());

    REQUIRE(cooked->meshes.size() == gltf->meshes.size());
    for (usize i = 0; i < gltf->meshes.size(); ++i)
    {
        CAPTURE(i);
        CHECK(cooked->meshes[i].name == gltf->meshes[i].name);
        CHECK((cooked->meshes[i].bounds == gltf->meshes[i].bounds));
        REQUIRE(cooked->meshes[i].parts.size() == gltf->meshes[i].parts.size());
        for (usize part = 0; part < gltf->meshes[i].parts.size(); ++part)
        {
            CHECK(cooked->meshes[i].parts[part].indexCount == gltf->meshes[i].parts[part].indexCount);
            CHECK(cooked->meshes[i].parts[part].material == gltf->meshes[i].parts[part].material);
        }
    }
    REQUIRE(cooked->images.size() == gltf->images.size());
    for (usize i = 0; i < gltf->images.size(); ++i)
    {
        CAPTURE(i);
        CHECK(cooked->images[i].name == gltf->images[i].name);
        const kay::assets::Image& image = cooked->images[i].image;
        CHECK(image.width == gltf->images[i].image.width);
        CHECK((image.format == PixelFormat::Rgba8));
        CHECK((image.colorSpace == gltf->images[i].image.colorSpace));
        CHECK(image.levels.size() == gltf->images[i].image.levels.size());
        CHECK(std::ranges::equal(image.levelPixels(0), gltf->images[i].image.levelPixels(0)));
    }
    REQUIRE(cooked->materials.size() == gltf->materials.size());
    for (usize i = 0; i < gltf->materials.size(); ++i)
    {
        CAPTURE(i);
        CHECK(cooked->materials[i].name == gltf->materials[i].name);
        CHECK(cooked->materials[i].baseColorTexture == gltf->materials[i].baseColorTexture);
        CHECK(cooked->materials[i].normalTexture == gltf->materials[i].normalTexture);
        CHECK(cooked->materials[i].roughnessFactor == gltf->materials[i].roughnessFactor);
    }
    REQUIRE(cooked->nodes.size() == gltf->nodes.size());
    for (usize i = 0; i < gltf->nodes.size(); ++i)
    {
        CHECK(cooked->nodes[i].worldTransform == gltf->nodes[i].worldTransform);
    }
    CHECK(cooked->lights.size() == gltf->lights.size());

    // And the image that stands alone.
    const CookedSource* const alone = index.find("textures/alone.png");
    REQUIRE(alone != nullptr);
    const std::optional<kay::assets::Image> cookedImage =
        kay::assets::loadCookedImage(content.files(), "content:/.cooked", alone->guid);
    const std::optional<kay::assets::Image> image =
        kay::import::loadImage(content.folder() / "textures" / "alone.png");
    REQUIRE(cookedImage.has_value());
    REQUIRE(image.has_value());
    CHECK(std::ranges::equal(cookedImage->levelPixels(0), image->levelPixels(0)));
}

TEST_CASE("cook::cookContent: what has not changed is not made again")
{
    const Content content;
    const CookReport first = content.cook();
    const std::string index = content.read(".cooked/index.json");
    std::error_code error;
    const auto written = std::filesystem::last_write_time(content.cookedFolder() / "index.json", error);

    CookReport report = content.cook();
    CHECK(report.cooked == 0);
    CHECK(report.upToDate == 2);
    CHECK(report.filesWritten == 0);
    CHECK(report.filesReused == 0);
    CHECK(report.totalBytes == first.totalBytes);
    CHECK((std::filesystem::last_write_time(content.cookedFolder() / "index.json", error) == written));

    // An image of the scene changes: only its files are made again, one as a color and one as numbers,
    // because the materials use it as both, and that of the scene, which has the key.
    content.copy("orange_16x8.jpg", "scenes/rgba_2x2.png");
    report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.upToDate == 1);
    CHECK(report.filesWritten == 3);
    CHECK(report.filesWritten + report.filesReused == first.filesWritten - 1);
    CHECK(report.filesRemoved == 0);

    // Back as it was: the same Guids, and the same index to the last byte.
    content.copy("rgba_2x2.png", "scenes/rgba_2x2.png");
    CHECK(content.cook().cooked == 1);
    CHECK(content.read(".cooked/index.json") == index);

    // A cooked file that is not there any more, or is not whole, is made again, and it alone.
    const std::vector<std::string> files = content.cookedFiles();
    REQUIRE(files.size() > 2);
    content.remove(".cooked/" + files[0]);
    content.write(".cooked/" + files[1], "cut");
    report = content.cook();
    CHECK(report.filesWritten >= 2);
    CHECK(content.cookedFiles() == files);
    CHECK(content.cook().cooked == 0);

    // Without the index the files are still good: their headers say what they were made from.
    content.remove(".cooked/index.json");
    report = content.cook();
    CHECK(report.cooked == 2);
    CHECK(report.filesReused > 0);
    CHECK(content.read(".cooked/index.json") == index);

    // --force makes everything again, and it comes out the same.
    report = content.cook(true);
    CHECK(report.cooked == 2);
    CHECK(report.filesReused == 0);
    CHECK(report.filesWritten == first.filesWritten);
    CHECK(content.read(".cooked/index.json") == index);
}

TEST_CASE("cook::cookContent: every mesh has a file with its shapes for the collisions")
{
    const Content content;
    const CookReport first = content.cook();
    REQUIRE(first.failed == 0);
    const CookedIndex index = content.index();
    const CookedSource* const source = index.find("scenes/scene.gltf");
    REQUIRE(source != nullptr);
    const auto count = [source](CookedKind kind)
    {
        return std::ranges::count(source->files, kind, &CookedFileEntry::kind);
    };
    CHECK(count(CookedKind::Collision) == count(CookedKind::Mesh));

    const std::optional<kay::assets::CookedScene> scene =
        kay::assets::openCookedScene(content.files(), "content:/.cooked", source->guid);
    REQUIRE(scene.has_value());
    {
        const kay::physics::PhysicsLibrary physics;
        u32 shapes = 0;
        for (const kay::Guid& mesh : scene->meshes)
        {
            const std::string name =
                kay::assets::cookedFileName(kay::assets::cookedCollisionGuid(mesh), CookedKind::Collision);
            CAPTURE(name);
            const auto bytes = content.files().readFile("content:/.cooked/" + name);
            REQUIRE(bytes.has_value());
            const std::optional<kay::assets::CookedCollision> collision =
                kay::assets::readCookedCollision(*bytes, name);
            REQUIRE(collision.has_value());
            CHECK(collision->format == kay::physics::CollisionShape::formatVersion());
            CHECK(collision->surface.empty() == collision->solid.empty());
            if (!collision->surface.empty())
            {
                CHECK(kay::physics::CollisionShape::load(collision->surface).has_value());
                CHECK(kay::physics::CollisionShape::load(collision->solid).has_value());
                ++shapes;
            }
        }
        CHECK(shapes > 0);
    } // the cooks have a PhysicsLibrary of their own, and there is one at a time

    // Another scale of a node asks for other shapes of its mesh and of those below it, and only for them.
    std::string gltf = content.read("scenes/scene.gltf");
    const usize at = gltf.find("\"scale\"");
    REQUIRE(at != std::string::npos);
    const usize open = gltf.find('[', at);
    gltf.replace(open, gltf.find(']', at) + 1 - open, "[7, 7, 7]");
    content.write("scenes/scene.gltf", gltf);
    const CookReport report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.filesWritten == 3); // the shapes of two meshes, and the scene
    CHECK(report.filesRemoved == 0);
}

TEST_CASE("cook::cookContent: the settings of the .meta file")
{
    const Content content;
    REQUIRE(content.cook().failed == 0);
    const CookedIndex before = content.index();

    // The images are compressed, each one for its use.
    const CookedSource* const scene = before.find("scenes/scene.gltf");
    REQUIRE(scene != nullptr);
    const std::optional<SceneAsset> cooked =
        kay::assets::loadCookedScene(content.files(), "content:/.cooked", scene->guid);
    REQUIRE(cooked.has_value());
    REQUIRE(cooked->images.size() == 3);
    CHECK((cooked->images[0].image.format == PixelFormat::Bc7));
    CHECK((cooked->images[0].image.colorSpace == ColorSpace::Srgb));
    CHECK((cooked->images[1].image.format == PixelFormat::Bc7));
    CHECK((cooked->images[1].image.colorSpace == ColorSpace::Linear));
    CHECK((cooked->images[2].image.format == PixelFormat::Bc5));

    // An image cooked as one number and not as a color.
    content.set("textures/alone.png", "colorAndAlpha", "mask");
    CookReport report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.upToDate == 1);
    const CookedIndex after = content.index();
    REQUIRE(after.find("textures/alone.png") != nullptr);
    CHECK((after.find("textures/alone.png")->guid == before.find("textures/alone.png")->guid));
    CHECK_FALSE((after.find("textures/alone.png")->key == before.find("textures/alone.png")->key));
    const std::optional<kay::assets::Image> image = kay::assets::loadCookedImage(
        content.files(), "content:/.cooked", after.find("textures/alone.png")->guid);
    REQUIRE(image.has_value());
    CHECK((image->format == PixelFormat::Bc4));
    CHECK((image->colorSpace == ColorSpace::Linear));

    // A .meta with a mistake is an error, and is left as it is: the Guid inside it must not be lost. What was
    // cooked before stays.
    for (const std::string_view wrong : {"", "{ not JSON", "{\"version\": 1}",
                                         "{\"version\": 2, \"guid\": \"00000000000000010000000000000002\"}",
                                         "{\"version\": 1, \"guid\": \"0123\"}",
                                         "{\"version\": 1, \"guid\": \"00000000000000010000000000000002\", "
                                         "\"import\": {\"use\": \"red\"}}",
                                         "{\"version\": 1, \"guid\": \"00000000000000010000000000000002\", "
                                         "\"import\": {\"compressTextures\": 1}}",
                                         "{\"version\": 1, \"guid\": \"00000000000000010000000000000002\", "
                                         "\"import\": {\"textureReduction\": 11}}",
                                         "{\"version\": 1, \"guid\": \"00000000000000010000000000000002\", "
                                         "\"import\": {\"closedParts\": true}}"})
    {
        CAPTURE(wrong);
        content.write("textures/alone.png.meta", wrong);
        report = content.cook();
        CHECK(report.failed == 1);
        CHECK(report.upToDate == 1);
        CHECK(content.read("textures/alone.png.meta") == wrong);
        CHECK(pathsOf(content.index()) == Paths{"scenes/scene.gltf", "textures/alone.png"});
        CHECK(report.filesRemoved == 0);
    }
}

TEST_CASE("cook::cookContent: the materials that the .meta file makes transparent")
{
    const Content content;
    REQUIRE(content.cook().failed == 0);
    const auto material = [&content](usize index)
    {
        const CookedIndex cooked = content.index();
        const CookedSource* const source = cooked.find("scenes/scene.gltf");
        REQUIRE(source != nullptr);
        const std::optional<SceneAsset> scene =
            kay::assets::loadCookedScene(content.files(), "content:/.cooked", source->guid);
        REQUIRE(scene.has_value());
        REQUIRE(index < scene->materials.size());
        return scene->materials[index];
    };
    const std::string asWritten = content.read("scenes/scene.gltf.meta");
    CHECK(asWritten.find("transparentMaterials") == std::string::npos); // nobody needs it but a few
    CHECK((material(1).alphaMode == AlphaMode::Opaque));

    content.set("scenes/scene.gltf", "\"import\": {",
                "\"import\": { \"transparentMaterials\": {\"Plain\": 0.25},");
    CookReport report = content.cook();
    CHECK(report.failed == 0);
    CHECK(report.cooked == 1);
    CHECK((material(1).alphaMode == AlphaMode::Blend));
    CHECK(material(1).baseColorFactor[3] == 0.25f);
    CHECK((material(0).alphaMode == AlphaMode::Mask)); // the others stay as they are
    CHECK(content.cook().upToDate == 2);

    content.set("scenes/scene.gltf", "0.25", "0.75");
    CHECK(content.cook().cooked == 1);
    CHECK(material(1).baseColorFactor[3] == 0.75f);

    // A material that is not there, and values that are not an alpha.
    for (const std::string_view wrong :
         {"{\"Plane\": 0.25}", "{\"Plain\": 1.5}", "{\"Plain\": \"glass\"}", "{}", "0.25"})
    {
        CAPTURE(wrong);
        content.write("scenes/scene.gltf.meta", asWritten);
        content.set("scenes/scene.gltf", "\"import\": {",
                    "\"import\": { \"transparentMaterials\": " + std::string(wrong) + ",");
        CHECK(content.cook().failed == 1);
    }
}

TEST_CASE("cook::cookContent: the .meta says what the physics can move, and what things are made of")
{
    const Content content;
    REQUIRE(content.cook().failed == 0);
    const auto load = [&content]
    {
        const CookedIndex cooked = content.index();
        const CookedSource* const source = cooked.find("scenes/scene.gltf");
        REQUIRE(source != nullptr);
        std::optional<SceneAsset> scene =
            kay::assets::loadCookedScene(content.files(), "content:/.cooked", source->guid);
        REQUIRE(scene.has_value());
        return std::move(*scene);
    };
    const auto findNode = [](const SceneAsset& scene, std::string_view name)
    {
        const auto node = std::ranges::find(scene.nodes, name, &kay::assets::Node::name);
        REQUIRE(node != scene.nodes.end());
        return static_cast<kay::u32>(node - scene.nodes.begin());
    };
    const SceneAsset before = load();
    CHECK(before.nodes[findNode(before, "PanelNode")].mass == 0.0f);
    CHECK(before.materials[1].surface.empty());

    const std::string asWritten = content.read("scenes/scene.gltf.meta");
    content.set("scenes/scene.gltf", "\"import\": {",
                "\"import\": { \"movableObjects\": {\"PanelNode\": 12.5}, "
                "\"attachedObjects\": {\"PanelNode\": \"WedgeNode\"}, \"surfaces\": {\"Plain\": \"wood\"},");
    CHECK(content.cook().failed == 0);
    const SceneAsset after = load();
    CHECK(after.materials[1].surface == "wood");
    CHECK(after.materials[0].surface.empty());
    REQUIRE(after.nodes.size() == before.nodes.size());
    // The node that came first is now a child of one that came after it, in the same place.
    const kay::assets::Node& panel = after.nodes[findNode(after, "PanelNode")];
    CHECK(panel.mass == 12.5f);
    CHECK(panel.parent == findNode(after, "WedgeNode"));
    CHECK((panel.worldTransform == before.nodes[findNode(before, "PanelNode")].worldTransform));
    const kay::math::Mat4 place = kay::math::matrixFromColumns(after.nodes[panel.parent].worldTransform) *
                                  kay::math::matrixFromColumns(panel.localTransform);
    const kay::math::Mat4 world = kay::math::matrixFromColumns(panel.worldTransform);
    for (int column = 0; column < 4; ++column)
    {
        CHECK(glm::length(place[column] - world[column]) < 1e-5f);
    }
    for (kay::usize i = 0; i < after.nodes.size(); ++i)
    {
        CAPTURE(i);
        CHECK((after.nodes[i].parent == kay::assets::kNoIndex || after.nodes[i].parent < i));
    }
    CHECK(content.cook().upToDate == 2);

    // Names that are not there, a node without a mesh, a node inside itself, and values that make no sense.
    for (const std::string_view wrong :
         {"\"movableObjects\": {\"Panel\": 1}", "\"movableObjects\": {\"Root\": 1}",
          "\"movableObjects\": {\"PanelNode\": 0}", "\"movableObjects\": {\"PanelNode\": \"heavy\"}",
          "\"movableObjects\": {}", "\"attachedObjects\": {\"Root\": \"PanelNode\"}",
          "\"attachedObjects\": {\"PanelNode\": \"Nobody\"}", "\"attachedObjects\": {\"PanelNode\": 3}",
          "\"surfaces\": {\"Plane\": \"wood\"}", "\"surfaces\": {\"Plain\": \"\"}"})
    {
        CAPTURE(wrong);
        content.write("scenes/scene.gltf.meta", asWritten);
        content.set("scenes/scene.gltf", "\"import\": {", "\"import\": { " + std::string(wrong) + ",");
        CHECK(content.cook().failed == 1);
    }
}

TEST_CASE("cook::cookContent: sources that move, go away, or come with the .meta of another")
{
    const Content content;
    REQUIRE(content.cook().failed == 0);
    const kay::Guid guid = content.index().find("textures/alone.png")->guid;

    // Moved with its .meta: the same asset, whose file is still good.
    std::error_code error;
    for (const std::string_view end : {"", ".meta"})
    {
        std::filesystem::rename(content.folder() / ("textures/alone.png" + std::string(end)),
                                content.folder() / ("textures/moved.png" + std::string(end)), error);
        REQUIRE_FALSE(error);
    }
    CookReport report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.filesWritten == 0);
    CHECK(report.filesRemoved == 0);
    REQUIRE(content.index().find("textures/moved.png") != nullptr);
    CHECK((content.index().find("textures/moved.png")->guid == guid));

    // Copied with its .meta: two assets cannot have the same Guid. The first, by name, keeps it.
    content.copy("orange_16x8.jpg", "textures/other.jpg");
    content.write("textures/other.jpg.meta", content.read("textures/moved.png.meta"));
    report = content.cook();
    CHECK(report.failed == 1);
    CHECK(content.index().find("textures/other.jpg") == nullptr);
    content.remove("textures/other.jpg.meta");
    CHECK(content.cook().cooked == 1);
    CHECK(content.index().find("textures/other.jpg") != nullptr);

    // Gone: its cooked files go too, with those that an older kay-cook called by other names, and nothing
    // else of the folder does.
    content.write(".cooked/" + kay::toString(guid) + ".kimage", "of the cooker of before");
    content.write(".cooked/notes.txt", "of somebody else");
    content.write(".cooked/name.kimage", "of somebody else too");
    content.remove("scenes/scene.gltf");
    report = content.cook();
    CHECK(report.failed == 0);
    CHECK(report.filesRemoved > 0);
    CHECK_FALSE(content.files().info("content:/.cooked/" + kay::toString(guid) + ".kimage").has_value());
    CHECK(content.read(".cooked/notes.txt") == "of somebody else");
    CHECK(content.read(".cooked/name.kimage") == "of somebody else too");
    // The images that were of the scene stand alone now.
    CHECK(pathsOf(content.index()) ==
          Paths{"scenes/orange_16x8.jpg", "scenes/rgba_2x2.png", "textures/moved.png", "textures/other.jpg"});
}

TEST_CASE("cook::cookContent: a source that cannot be cooked leaves the others, and what was made of it")
{
    const Content content;
    // The first time, with an image missing: nothing of the scene, and its other images are not taken for
    // assets.
    content.remove("scenes/orange_16x8.jpg");
    CookReport report = content.cook();
    CHECK(report.failed == 1);
    CHECK(report.cooked == 1);
    CHECK(pathsOf(content.index()) == Paths{"textures/alone.png"});
    CHECK_FALSE(content.files().info("content:/scenes/rgba_2x2.png.meta").has_value());

    content.copy("orange_16x8.jpg", "scenes/orange_16x8.jpg");
    CHECK(content.cook().failed == 0);
    const std::vector<std::string> files = content.cookedFiles();

    // Then with an image that is not one, and with a file that is not a scene: the scene of before stays.
    content.write("scenes/orange_16x8.jpg", "not a picture");
    report = content.cook();
    CHECK(report.failed == 1);
    CHECK(content.cookedFiles() == files);
    content.write("scenes/scene.gltf", "{ not a scene");
    report = content.cook();
    CHECK(report.failed == 1);
    CHECK(report.upToDate == 1);
    CHECK(content.cookedFiles() == files);
    CHECK(content.index().find("scenes/scene.gltf") != nullptr);

    // A content folder that is not there.
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create();
    REQUIRE(jobs.has_value());
    kay::cook::CookOptions options;
    options.contentFolder = content.folder() / "missing";
    options.cookedFolder = content.folder() / "elsewhere";
    const ExpectedErrors expectedErrors;
    const kay::physics::PhysicsLibrary physics;
    CHECK_FALSE(kay::cook::cookContent(options, *jobs).has_value());
}

TEST_CASE("cook::cookContent: the package has what the folder has, and is made again when that changes")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    CookReport report = content.cook(false, path);
    CHECK(report.packageWritten);
    CHECK(report.filesRemoved == 0);

    kay::io::FileSystem packaged;
    REQUIRE(packaged.mountPackage("content", path));
    std::vector<std::string> names = content.cookedFiles();
    std::erase(names, "content.kpak");
    CHECK(names.size() > 3);
    names.emplace_back("index.json");
    for (const std::string& name : names)
    {
        CAPTURE(name);
        const auto bytes = packaged.readFile("content:/.cooked/" + name);
        CHECK(bytes.has_value());
        CHECK((bytes == content.files().readFile("content:/.cooked/" + name)));
    }
    CHECK(packaged.listDirectory("content:/.cooked")->size() == names.size());

    CHECK_FALSE(content.cook(false, path).packageWritten); // nothing has changed
    CHECK(content.cook(true, path).packageWritten);
    content.set("textures/alone.png", "\"use\": \"colorAndAlpha\"", "\"use\": \"data\"");
    CHECK(content.cook().cooked == 1); // the folder alone, and the package is behind
    CHECK(content.cook(false, path).packageWritten);
    CHECK_FALSE(content.cook(false, path).packageWritten);
    // One that cannot be read is made again.
    content.write(".cooked/content.kpak", "not a package");
    CHECK(content.cook(false, path).packageWritten);
    CHECK_FALSE(content.cook(false, path).packageWritten);
}

TEST_CASE("cook::cookContent: the sounds go into the package as they are, if they can be played")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    const std::vector<std::byte> sound = kay::tests::wavFile(kay::tests::sineSound(0.01));
    content.write("scenes/sine.wav", {reinterpret_cast<const char*>(sound.data()), sound.size()});
    CookReport report = content.cook(false, path);
    CHECK(report.cooked == 2); // it is not a source
    CHECK(report.failed == 0);
    CHECK(content.read("scenes/sine.wav.meta").empty());
    const auto packaged = [&path]
    {
        kay::io::FileSystem files;
        REQUIRE(files.mountPackage("content", path));
        return files.info("content:/scenes/sine.wav") ? files.readFile("content:/scenes/sine.wav")
                                                      : std::nullopt;
    };
    CHECK((packaged() == sound));

    // Another program saves it as something else.
    const kay::tests::ExpectedErrors expected;
    content.write("scenes/sine.wav", "OggS");
    report = content.cook(false, path);
    CHECK(report.failed == 1);
    CHECK_FALSE(packaged().has_value());
}

TEST_CASE("cook::cookContent: a file of sound events goes into the package if its sounds are there")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    const std::vector<std::byte> sound = kay::tests::wavFile(kay::tests::sineSound(0.01));
    content.write("scenes/sine.wav", {reinterpret_cast<const char*>(sound.data()), sound.size()});
    const auto isPackaged = [&path]
    {
        kay::io::FileSystem files;
        REQUIRE(files.mountPackage("content", path));
        return files.info("content:/scenes/test.sounds.json").has_value();
    };
    content.write("scenes/test.sounds.json",
                  R"({"version": 1, "events": {"Bell": {"sounds": ["sine.wav"]}}})");
    CHECK(content.cook(false, path).failed == 0);
    CHECK(isPackaged());

    // A sound that is not there, and then a mistake in what is good JSON.
    const kay::tests::ExpectedErrors expected;
    content.write("scenes/test.sounds.json",
                  R"({"version": 1, "events": {"Bell": {"sounds": ["sine.wav", "cosine.wav"]}}})");
    CHECK(content.cook(false, path).failed == 1);
    CHECK_FALSE(isPackaged());
    content.write("scenes/test.sounds.json",
                  R"({"version": 1, "events": {"Bell": {"sounds": ["sine.wav"], "bus": "all"}}})");
    CHECK(content.cook(false, path).failed == 1);
    CHECK_FALSE(isPackaged());
}

TEST_CASE("cook::cookContent: a long sound is only for the events that stream it")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    const std::vector<std::byte> sound = kay::tests::wavFile(kay::tests::sineSound(61.0));
    content.write("scenes/a_long.wav", {reinterpret_cast<const char*>(sound.data()), sound.size()});
    content.write("scenes/test.sounds.json",
                  R"({"version": 1, "events": {"Music": {"sounds": ["a_long.wav"], "streams": true}}})");
    CHECK(content.cook(false, path).failed == 0);

    const kay::tests::ExpectedErrors expected;
    content.write("scenes/test.sounds.json",
                  R"({"version": 1, "events": {"Music": {"sounds": ["a_long.wav"]}}})");
    CHECK(content.cook(false, path).failed == 1);
    kay::io::FileSystem files;
    REQUIRE(files.mountPackage("content", path));
    CHECK(files.info("content:/scenes/a_long.wav").has_value()); // nothing is wrong with it
    CHECK_FALSE(files.info("content:/scenes/test.sounds.json").has_value());
}

TEST_CASE("cook::cookContent: a sound in Ogg Vorbis goes into the package too")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    std::ifstream file(std::filesystem::path(KAY_TEST_DATA_DIR) / "audio/data/two_sines.ogg",
                       std::ios::binary);
    const std::string sound{std::istreambuf_iterator<char>(file), {}};
    REQUIRE(sound.size() > 4096);
    content.write("scenes/two_sines.ogg", sound);
    CHECK(content.cook(false, path).failed == 0);
    kay::io::FileSystem files;
    REQUIRE(files.mountPackage("content", path));
    CHECK(files.info("content:/scenes/two_sines.ogg").has_value());

    const kay::tests::ExpectedErrors expected;
    content.write("scenes/two_sines.ogg", std::string_view(sound).substr(0, 2000));
    CHECK(content.cook(false, path).failed == 1);
}

TEST_CASE("cook::cookContent: the data files go into the package as they are")
{
    const Content content;
    const std::filesystem::path path = content.cookedFolder() / "content.kpak";
    content.write("scenes/data.json", "{ \"version\": 1 }");
    CookReport report = content.cook(false, path);
    CHECK(report.cooked == 2); // it is not a source
    CHECK(report.failed == 0);
    CHECK(content.read("scenes/data.json.meta").empty());
    const auto packaged = [&path](std::string_view name)
    {
        kay::io::FileSystem files;
        REQUIRE(files.mountPackage("content", path));
        return files.info(name) ? files.readText(name) : std::nullopt;
    };
    CHECK((packaged("content:/scenes/data.json") == "{ \"version\": 1 }"));
    CHECK_FALSE(content.cook(false, path).packageWritten);

    // Changed, one more, one less.
    content.write("scenes/data.json", "{ \"version\": 2 }");
    CHECK(content.cook(false, path).packageWritten);
    CHECK((packaged("content:/scenes/data.json") == "{ \"version\": 2 }"));
    content.write("other.JSON", "[]");
    CHECK(content.cook(false, path).packageWritten);
    CHECK((packaged("content:/other.JSON") == "[]"));
    content.remove("scenes/data.json");
    CHECK(content.cook(false, path).packageWritten);
    CHECK_FALSE(packaged("content:/scenes/data.json").has_value());
    CHECK_FALSE(content.cook(false, path).packageWritten);

    // One with a mistake is found here, not by the program that reads it.
    content.write("other.JSON", "[,]");
    report = content.cook(false, path);
    CHECK(report.failed == 1);
    CHECK(report.packageWritten);
    CHECK_FALSE(packaged("content:/other.JSON").has_value());
}

TEST_CASE("cook::importLevel: a level of what a glTF file places, and only once")
{
    const Content content;
    REQUIRE(importTestLevel(content));
    const std::optional<kay::scene::Level> level = sourceLevel(content);
    REQUIRE(level.has_value());
    REQUIRE(level->models.size() == 1);
    CHECK(level->models[0].path == "scenes/scene.gltf");
    const std::optional<kay::cook::AssetMeta> model =
        kay::cook::loadOrCreateMeta(content.files(), "content:/scenes/scene.gltf", CookedKind::Scene);
    REQUIRE(model.has_value());
    CHECK((level->models[0].guid == model->guid));
    CHECK(level->nodes.size() == 5);
    CHECK(content.files().info("content:/levels/scene.level.json.meta").has_value());

    // What somebody has changed in it is not lost by mistake.
    const std::string meta = content.read("levels/scene.level.json.meta");
    content.write(kLevelPath, "changed by hand");
    CHECK_FALSE(importTestLevel(content));
    CHECK(content.read(kLevelPath) == "changed by hand");
    CHECK(importTestLevel(content, true));
    CHECK((sourceLevel(content) == level));
    CHECK(content.read("levels/scene.level.json.meta") == meta);

    // The lights that the sandbox saved beside the scene are those of the level.
    content.write("scenes/scene.lights.gltf", R"({
        "asset": {"version": "2.0"},
        "extensionsUsed": ["KHR_lights_punctual"],
        "extensions": {"KHR_lights_punctual": {"lights": [{"type": "point", "intensity": 31}]}},
        "nodes": [{"name": "Saved", "translation": [1, 2, 3],
                   "extensions": {"KHR_lights_punctual": {"light": 0}}}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })");
    CHECK(importTestLevel(content, true));
    const std::optional<kay::scene::Level> lit = sourceLevel(content);
    REQUIRE(lit.has_value());
    CHECK(std::ranges::count_if(lit->nodes, [](const kay::scene::LevelNode& node)
                                { return node.light.has_value(); }) == 1);
    CHECK(lit->nodes.back().name == "Saved");
    CHECK(lit->nodes.back().light->intensity == 31.0f);

    // What cannot be: a scene that is not there, which leaves nothing behind, and a name that is not one of
    // a level.
    const ExpectedErrors expectedErrors;
    kay::cook::LevelImportOptions options;
    options.contentFolder = content.folder();
    options.scene = "scenes/missing.glb";
    CHECK_FALSE(kay::cook::importLevel(options));
    CHECK_FALSE(content.files().info("content:/scenes/missing.glb.meta").has_value());
    options.scene = "scenes/scene.gltf";
    options.level = "levels/other.json";
    CHECK_FALSE(kay::cook::importLevel(options));
    options.level = "other/other.level.json";
    CHECK(kay::cook::importLevel(options));
    CHECK(content.files().info("content:/other/other.level.json").has_value());
}

TEST_CASE("cook::cookContent: a level, after the scene that has its meshes")
{
    const Content content;
    REQUIRE(importTestLevel(content));
    const std::optional<kay::scene::Level> level = sourceLevel(content);
    REQUIRE(level.has_value());
    const std::filesystem::path package = content.cookedFolder() / "content.kpak";
    CookReport report = content.cook(false, package);
    CHECK(report.failed == 0);
    CHECK(report.skipped == 0);
    CHECK(report.cooked == 3);
    const CookedIndex index = content.index();
    const CookedSource* const cooked = index.find(kLevelPath);
    REQUIRE(cooked != nullptr);
    CHECK((cooked->kind == CookedKind::Level));
    CHECK(cooked->files.size() == 1);

    // From the folder and from the package, it is the one of the source.
    CHECK((kay::scene::openCookedLevel(content.files(), "content:/.cooked", cooked->guid) == level));
    kay::io::FileSystem packaged;
    REQUIRE(packaged.mountPackage("content", package));
    CHECK((kay::scene::openCookedLevel(packaged, "content:/.cooked", cooked->guid) == level));

    // And it shows what the scene does.
    const auto parts = kay::scene::openLevelParts(content.files(), "content:/.cooked", *level, "test");
    REQUIRE(parts.has_value());
    const auto scene =
        kay::assets::openCookedScene(content.files(), "content:/.cooked", level->models[0].guid);
    REQUIRE(scene.has_value());
    CHECK((parts->meshes == scene->meshes));
    CHECK((parts->images == scene->images));
    REQUIRE(parts->asset.nodes.size() == scene->asset.nodes.size());
    for (usize i = 0; i < parts->asset.nodes.size(); ++i)
    {
        CAPTURE(i);
        CHECK(parts->asset.nodes[i].mesh == scene->asset.nodes[i].mesh);
        CHECK(parts->asset.nodes[i].worldTransform == scene->asset.nodes[i].worldTransform);
    }

    report = content.cook(false, package);
    CHECK(report.upToDate == 3);
    CHECK_FALSE(report.packageWritten);
    // A change to the level alone, then one to its model.
    std::string text = content.read(kLevelPath);
    const usize at = text.find("\"Sun\"");
    REQUIRE(at != std::string::npos);
    content.write(kLevelPath, text.replace(at, 5, "\"Moon\""));
    report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.upToDate == 2);
    content.copy("orange_16x8.jpg", "scenes/rgba_2x2.png");
    report = content.cook();
    CHECK(report.cooked == 2);
    CHECK(report.failed == 0);
}

TEST_CASE("cook::cookContent: the meshes that a level lights are laid flat, and no others")
{
    const Content content;
    REQUIRE(importTestLevel(content));
    std::optional<kay::scene::Level> level = sourceLevel(content);
    REQUIRE(level.has_value());
    // The layouts of the cooked meshes, by their Guids.
    const auto layouts = [&content]
    {
        std::map<kay::Guid, kay::assets::LightmapLayout> found;
        const CookedIndex index = content.index();
        for (const CookedFileEntry& file : index.find("scenes/scene.gltf")->files)
        {
            if (file.kind != CookedKind::Mesh)
            {
                continue;
            }
            const auto bytes = content.files().readFile("content:/.cooked/" +
                                                        kay::assets::cookedFileName(file.guid, file.kind));
            REQUIRE(bytes.has_value());
            const auto mesh = kay::assets::readCookedMesh(*bytes, "test");
            REQUIRE(mesh.has_value());
            if (!mesh->lightmap.isEmpty())
            {
                found.emplace(file.guid, mesh->lightmap);
            }
        }
        return found;
    };

    // Everything stays still: every mesh that the level places has a layout, as fine as it asks for.
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.mass = 0.0f;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    std::map<kay::Guid, kay::scene::LightmapNeed> needs;
    kay::scene::addLightmapNeeds(*level, needs);
    REQUIRE_FALSE(needs.empty());
    const auto first = layouts();
    CHECK(first.size() == needs.size());
    for (const auto& [guid, layout] : first)
    {
        REQUIRE(needs.contains(guid));
        CHECK(layout.texelsPerUnit >= needs.at(guid).texelsPerUnit);
    }
    CookReport report = content.cook();
    CHECK(report.cooked == 0);
    CHECK(report.filesWritten == 0);

    // A change that asks for nothing else leaves the scene alone.
    level->nodes[0].name += " again";
    saveLevel(content, *level);
    report = content.cook();
    CHECK(report.cooked == 1);
    CHECK(report.failed == 0);

    // One mesh twice as fine: its file, and no other mesh's.
    const kay::Guid mesh = needs.begin()->first;
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.lightmapDensity = node.mesh == mesh ? 2.0f : 1.0f;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    const auto finer = layouts();
    CHECK(finer.size() == first.size());
    for (const auto& [guid, layout] : finer)
    {
        const bool isSame = layout.uvs == first.at(guid).uvs && layout.width == first.at(guid).width;
        CHECK(isSame == (guid != mesh));
    }

    // Excluded, and then something that moves.
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.lightmapDensity = node.mesh == mesh ? 0.0f : 1.0f;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    CHECK(layouts().size() == first.size() - 1);
    CHECK_FALSE(layouts().contains(mesh));
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.lightmapDensity = 1.0f;
        node.mass = node.mesh.isValid() ? 1.0f : 0.0f;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    CHECK(layouts().empty());

    // Without the level nobody asks for anything.
    content.remove(kLevelPath);
    CHECK(content.cook().failed == 0);
    CHECK(layouts().empty());
}

TEST_CASE("cook::cookContent: a level whose models are not there is left out, one with a mistake fails")
{
    const Content content;
    REQUIRE(importTestLevel(content));
    REQUIRE(content.cook().failed == 0);
    const std::string text = content.read(kLevelPath);
    const auto writeChanged = [&content, &text](std::string_view from, std::string_view to)
    {
        std::string changed = text;
        const usize at = changed.find(from);
        REQUIRE(at != std::string::npos);
        content.write(kLevelPath, changed.replace(at, from.size(), to));
    };

    // The room of the trials is downloaded apart: without it the rest of the content is good.
    writeChanged("scenes/scene.gltf", "scenes/downloaded.glb");
    CookReport report = content.cook();
    CHECK(report.skipped == 1);
    CHECK(report.failed == 0);
    CHECK(content.index().find(kLevelPath) == nullptr);

    // Mistakes: a mesh that nobody has, a file that is not a level, a model with the guid of something else.
    const std::optional<kay::scene::Level> level = kay::scene::levelFromText(text, "test");
    REQUIRE(level.has_value());
    const std::string mesh =
        kay::toString(level->nodes[1].mesh.isValid() ? level->nodes[1].mesh : level->nodes[3].mesh);
    writeChanged(mesh, "00000000-0000-4000-8000-000000000001");
    report = content.cook();
    CHECK(report.failed == 1);
    CHECK(report.skipped == 0);
    content.write(kLevelPath, "{ not a level");
    CHECK(content.cook().failed == 1);
    writeChanged(kay::toString(level->models[0].guid),
                 kay::toString(content.index().find("textures/alone.png")->guid));
    CHECK(content.cook().failed == 1);
    content.write(kLevelPath, text);
    CHECK(content.cook().failed == 0);
    CHECK(content.index().find(kLevelPath) != nullptr);
}

TEST_CASE("cook::cookContent: the lightmaps beside a level go with it, but for the meshes that have changed")
{
    const Content content;
    REQUIRE(importTestLevel(content));
    std::optional<kay::scene::Level> level = sourceLevel(content);
    REQUIRE(level.has_value());
    for (kay::scene::LevelNode& node : level->nodes)
    {
        node.mass = 0.0f;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    const auto lightmaps = [&content]
    {
        std::optional<kay::assets::Lightmaps> opened = kay::assets::openCookedLightmaps(
            content.files(), "content:/.cooked", content.index().find(kLevelPath)->guid);
        REQUIRE(opened.has_value());
        return std::move(*opened);
    };
    CHECK(lightmaps().isEmpty());

    // As kay-bake would write them: a page, where every object that gets a lightmap has a place.
    const std::filesystem::path path = content.folder() / kay::import::lightmapFilePath(kLevelPath);
    const kay::import::BakedLightmaps baked = testLightmaps(content, *level);
    REQUIRE(baked.places.size() > 1);
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create({});
    REQUIRE(jobs.has_value());
    REQUIRE(kay::import::writeLightmapFile(path, baked, *jobs));
    const std::filesystem::path package = content.cookedFolder() / "content.kpak";
    CookReport report = content.cook(false, package);
    CHECK(report.cooked == 1);
    CHECK(report.upToDate == 2);
    CHECK(report.failed == 0);
    const CookedIndex index = content.index();
    const CookedSource* const cooked = index.find(kLevelPath);
    CHECK(cooked->dependencies == Paths{"levels/scene.lightmaps"});
    REQUIRE(cooked->files.size() == 4);
    CHECK((cooked->files[0].kind == CookedKind::Level));
    CHECK((cooked->files[1].kind == CookedKind::Lightmaps));
    const auto placesOf = [](const kay::import::BakedLightmaps& from)
    {
        std::vector<kay::assets::LightmapPlace> places;
        for (const kay::import::BakedPlace& place : from.places)
        {
            places.push_back(place.place);
        }
        return places;
    };
    const kay::assets::Lightmaps first = lightmaps();
    CHECK((first.places == placesOf(baked)));
    REQUIRE(first.pages.size() == 1);

    // The package has them too, and the images are those that the pages say.
    kay::io::FileSystem packaged;
    REQUIRE(packaged.mountPackage("content", package));
    const auto light = kay::assets::loadCookedImage(packaged, "content:/.cooked", first.pages[0].light);
    const auto direction =
        kay::assets::loadCookedImage(packaged, "content:/.cooked", first.pages[0].direction);
    REQUIRE(light.has_value());
    REQUIRE(direction.has_value());
    CHECK((light->format == PixelFormat::Bc6h));
    CHECK((direction->format == PixelFormat::Bc7));
    CHECK(light->width == first.pages[0].width);
    CHECK(direction->height == first.pages[0].height);
    CHECK(content.cook().upToDate == 3);

    // An object that moves keeps its lightmap, which is where it was; one that is finer than it was, and so
    // has another layout, goes without, like those with the same mesh.
    level->nodes[0].position.x += 1.0f;
    saveLevel(content, *level);
    report = content.cook();
    CHECK(report.filesWritten == 2); // the level and the list: the images are the same
    CHECK((lightmaps() == first));
    const u32 changed = baked.places.front().place.node;
    const kay::Guid mesh = level->nodes[*kay::scene::findNode(*level, changed)].mesh;
    usize others = 0;
    for (const kay::import::BakedPlace& place : baked.places)
    {
        kay::scene::LevelNode& node = level->nodes[*kay::scene::findNode(*level, place.place.node)];
        node.lightmapDensity = node.mesh == mesh ? 3.0f : 1.0f;
        others += node.mesh == mesh ? 0u : 1u;
    }
    saveLevel(content, *level);
    CHECK(content.cook().failed == 0);
    REQUIRE(others > 0);
    CHECK(lightmaps().places.size() == others);
    CHECK(lightmaps().find(changed) == nullptr);

    // A file that is damaged is a mistake, and what there was stays; without one, there are none.
    content.write("levels/scene.lightmaps", "not the light of anything");
    CHECK(content.cook().failed == 1);
    CHECK(lightmaps().places.size() == others);
    content.remove("levels/scene.lightmaps");
    CHECK(content.cook().failed == 0);
    CHECK(lightmaps().isEmpty());
    CHECK(content.index().find(kLevelPath)->files.size() == 1);
}
