// SPDX-License-Identifier: MIT
// import::loadGltf, with the files of tests/import/data/ that make_test_gltf.py writes: scene.gltf with its
// buffer and images in separate files, the same scene as scene.glb, and requires_draco.gltf. The script
// describes the scene and what the loader should make of it.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/Image.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/ImageFile.h"
#include "kay/import/TextureBuilder.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

#ifndef KAY_TEST_DATA_DIR
#    error "KAY_TEST_DATA_DIR must name the tests folder (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::AlphaMode;
using kay::assets::ColorSpace;
using kay::assets::kNoIndex;
using kay::assets::LightType;
using kay::assets::Material;
using kay::assets::MeshVertex;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::import::TextureUse;
using kay::math::Aabb;
using kay::math::Vec3;
using kay::tests::ExpectedErrors;
using kay::tests::ScratchDirectory;

[[nodiscard]] std::filesystem::path dataPath(std::string_view name)
{
    return std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / std::filesystem::path(name);
}

// The scene makes warnings on purpose: a line primitive, and a mesh without tangents whose material has a
// normal map.
[[nodiscard]] std::optional<SceneAsset> loadQuietly(const std::filesystem::path& path)
{
    const ExpectedErrors expectedErrors;
    return kay::import::loadGltf(path);
}

template <usize N>
void checkValues(const std::array<f32, N>& actual, const std::array<f32, N>& expected)
{
    for (usize i = 0; i < N; ++i)
    {
        CAPTURE(i);
        CHECK(actual[i] == doctest::Approx(expected[i]));
    }
}

// The translation of a column-major transform.
[[nodiscard]] std::array<f32, 3> translation(const std::array<f32, 16>& transform)
{
    return {transform[12], transform[13], transform[14]};
}

void checkVertex(const MeshVertex& vertex, const std::array<f32, 3>& position,
                 const std::array<f32, 3>& normal, const std::array<f32, 2>& uv,
                 const std::array<f32, 4>& tangent)
{
    checkValues(vertex.position, position);
    checkValues(vertex.normal, normal);
    checkValues(vertex.uv, uv);
    checkValues(vertex.tangent, tangent);
}

void checkBounds(const Aabb& actual, const Vec3& min, const Vec3& max)
{
    CHECK(actual.min == min);
    CHECK(actual.max == max);
}

void copyDataFile(std::string_view name, const std::filesystem::path& folder)
{
    std::error_code error;
    REQUIRE(std::filesystem::copy_file(dataPath(name), folder / std::filesystem::path(name), error));
}

// What scene.gltf and scene.glb hold, which is the same.
void checkTestScene(const SceneAsset& scene)
{
    SUBCASE("nodes: parents first, without the node outside the scene")
    {
        REQUIRE(scene.nodes.size() == 5);
        const std::array<std::string_view, 5> names = {"Root", "PanelNode", "Lamp", "WedgeNode", "Sun"};
        const std::array<u32, 5> parents = {kNoIndex, 0, 0, 2, kNoIndex};
        const std::array<u32, 5> meshes = {kNoIndex, 0, kNoIndex, 1, kNoIndex};
        const std::array<u32, 5> lights = {kNoIndex, kNoIndex, 0, kNoIndex, 1};
        for (usize i = 0; i < names.size(); ++i)
        {
            CAPTURE(i);
            CHECK(scene.nodes[i].name == names[i]);
            CHECK(scene.nodes[i].parent == parents[i]);
            CHECK(scene.nodes[i].mesh == meshes[i]);
            CHECK(scene.nodes[i].light == lights[i]);
        }
        // Root: translated by (1, 2, 3); its X axis turned to -Z and scaled 2 times.
        checkValues(translation(scene.nodes[0].localTransform), {1.0f, 2.0f, 3.0f});
        checkValues(std::array<f32, 3>{scene.nodes[0].localTransform[0], scene.nodes[0].localTransform[1],
                                       scene.nodes[0].localTransform[2]},
                    {0.0f, 0.0f, -2.0f});
        // PanelNode, placed with a matrix 5 m along -Z of Root: Root turns that to -X and doubles it.
        checkValues(translation(scene.nodes[1].localTransform), {0.0f, 0.0f, -5.0f});
        checkValues(translation(scene.nodes[1].worldTransform), {-9.0f, 2.0f, 3.0f});
        // WedgeNode, 1 m along +Z of Lamp, which is 3 m above Root's origin.
        checkValues(translation(scene.nodes[3].worldTransform), {3.0f, 8.0f, 3.0f});
        // Sun: its Z axis turned to +Y, so its light (along -Z) shines down.
        checkValues(std::array<f32, 3>{scene.nodes[4].worldTransform[8], scene.nodes[4].worldTransform[9],
                                       scene.nodes[4].worldTransform[10]},
                    {0.0f, 1.0f, 0.0f});
    }

    SUBCASE("meshes: triangles only, every vertex attribute, flat normals where they are missing")
    {
        REQUIRE(scene.meshes.size() == 2);
        const SceneMesh& panel = scene.meshes[0];
        CHECK(panel.name == "Panel");
        // The quad and the triangle; the line is skipped.
        REQUIRE(panel.parts.size() == 2);
        CHECK(panel.parts[0].firstIndex == 0);
        CHECK(panel.parts[0].indexCount == 6);
        CHECK(panel.parts[0].material == 0);
        CHECK(panel.parts[1].firstIndex == 6);
        CHECK(panel.parts[1].indexCount == 3);
        CHECK(panel.parts[1].material == 1);
        REQUIRE(panel.vertices.size() == 7);
        CHECK(panel.indices == std::vector<u32>{0, 1, 2, 0, 2, 3, 4, 5, 6});
        // Each part has the box of its own vertices, the mesh the one around both.
        checkBounds(panel.parts[0].bounds, Vec3(-1.0f, -1.0f, 0.0f), Vec3(1.0f, 1.0f, 0.0f));
        checkBounds(panel.parts[1].bounds, Vec3(0.0f), Vec3(2.0f, 2.0f, 0.0f));
        checkBounds(panel.bounds, Vec3(-1.0f, -1.0f, 0.0f), Vec3(2.0f, 2.0f, 0.0f));
        // The quad, as written in the file.
        checkVertex(panel.vertices[0], {-1.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f},
                    {1.0f, 0.0f, 0.0f, 1.0f});
        checkVertex(panel.vertices[2], {1.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f},
                    {1.0f, 0.0f, 0.0f, 1.0f});
        // The triangle without normals: the normal of its plane, and no tangents.
        checkVertex(panel.vertices[4], {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f, 0.0f});
        checkVertex(panel.vertices[5], {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f, 0.0f});
        checkVertex(panel.vertices[6], {0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f},
                    {0.0f, 0.0f, 0.0f, 0.0f});

        // The wedge: 32-bit indices, normals, but neither uvs nor tangents.
        const SceneMesh& wedge = scene.meshes[1];
        CHECK(wedge.name == "Wedge");
        REQUIRE(wedge.parts.size() == 1);
        CHECK(wedge.parts[0].indexCount == 3);
        CHECK(wedge.parts[0].material == 0);
        checkBounds(wedge.parts[0].bounds, Vec3(0.0f, 0.0f, -1.0f), Vec3(1.0f, 0.0f, 0.0f));
        checkBounds(wedge.bounds, Vec3(0.0f, 0.0f, -1.0f), Vec3(1.0f, 0.0f, 0.0f));
        CHECK(wedge.indices == std::vector<u32>{0, 1, 2});
        REQUIRE(wedge.vertices.size() == 3);
        checkVertex(wedge.vertices[1], {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f, 0.0f});
    }

    SUBCASE("materials: every factor and texture, and glTF's defaults")
    {
        REQUIRE(scene.materials.size() == 2);
        const Material& painted = scene.materials[0];
        CHECK(painted.name == "Painted");
        checkValues(painted.baseColorFactor, {0.5f, 0.25f, 1.0f, 1.0f});
        CHECK(painted.baseColorTexture == 0);
        CHECK(painted.metallicFactor == doctest::Approx(0.25f));
        CHECK(painted.roughnessFactor == doctest::Approx(0.75f));
        CHECK(painted.metallicRoughnessTexture == 1);
        CHECK(painted.normalTexture == 2);
        CHECK(painted.normalScale == doctest::Approx(0.5f));
        CHECK(painted.occlusionTexture == 1);
        CHECK(painted.occlusionStrength == doctest::Approx(0.8f));
        checkValues(painted.emissiveFactor, {1.0f, 0.5f, 0.0f});
        CHECK(painted.emissiveStrength == doctest::Approx(4.0f));
        CHECK(painted.emissiveTexture == 0);
        CHECK(painted.alphaMode == AlphaMode::Mask);
        CHECK(painted.alphaCutoff == doctest::Approx(0.3f));
        CHECK(painted.doubleSided);

        const Material& plain = scene.materials[1];
        CHECK(plain.name == "Plain");
        checkValues(plain.baseColorFactor, {1.0f, 1.0f, 1.0f, 1.0f});
        CHECK(plain.metallicFactor == 1.0f);
        CHECK(plain.roughnessFactor == 1.0f);
        CHECK(plain.normalScale == 1.0f);
        CHECK(plain.occlusionStrength == 1.0f);
        checkValues(plain.emissiveFactor, {0.0f, 0.0f, 0.0f});
        CHECK(plain.emissiveStrength == 1.0f);
        for (const u32 texture : {plain.baseColorTexture, plain.metallicRoughnessTexture, plain.normalTexture,
                                  plain.occlusionTexture, plain.emissiveTexture})
        {
            CHECK(texture == kNoIndex);
        }
        CHECK(plain.alphaMode == AlphaMode::Opaque);
        CHECK(plain.alphaCutoff == doctest::Approx(0.5f));
        CHECK_FALSE(plain.doubleSided);
    }

    SUBCASE("images: one for each image and color space, with mipmaps")
    {
        REQUIRE(scene.images.size() == 3);
        CHECK(scene.images[0].name == "Checker");
        CHECK(scene.images[0].image.colorSpace == ColorSpace::Srgb);
        CHECK(scene.images[1].name == "orange_16x8.jpg");
        CHECK(scene.images[1].image.colorSpace == ColorSpace::Linear);
        CHECK(scene.images[1].image.width == 16);
        CHECK(scene.images[1].image.height == 8);
        CHECK(scene.images[1].image.levels.size() == 5);
        CHECK(scene.images[2].name == "Checker");
        CHECK(scene.images[2].image.colorSpace == ColorSpace::Linear);
        // The pixels are those loadImage gives for the same file, also when the PNG is inside a .glb.
        kay::assets::ImageLoadOptions srgb;
        srgb.colorSpace = ColorSpace::Srgb;
        const std::optional<kay::assets::Image> checker =
            kay::import::loadImage(dataPath("rgba_2x2.png"), srgb);
        REQUIRE(checker.has_value());
        CHECK(scene.images[0].image.width == checker->width);
        CHECK(scene.images[0].image.height == checker->height);
        CHECK(scene.images[0].image.levels.size() == checker->levels.size());
        CHECK(scene.images[0].image.pixels == checker->pixels);
    }

    SUBCASE("lights of KHR_lights_punctual, placed or not")
    {
        REQUIRE(scene.lights.size() == 3);
        CHECK(scene.lights[0].name == "Spot");
        CHECK(scene.lights[0].type == LightType::Spot);
        checkValues(scene.lights[0].color, {1.0f, 0.9f, 0.8f});
        CHECK(scene.lights[0].intensity == doctest::Approx(100.0f));
        CHECK(scene.lights[0].range == doctest::Approx(10.0f));
        CHECK(scene.lights[0].innerConeAngle == doctest::Approx(0.2f));
        CHECK(scene.lights[0].outerConeAngle == doctest::Approx(0.5f));
        CHECK(scene.lights[1].name == "SunLight");
        CHECK(scene.lights[1].type == LightType::Directional);
        CHECK(scene.lights[1].intensity == doctest::Approx(5.0f));
        CHECK(scene.lights[1].range == 0.0f);
        CHECK(scene.lights[2].name == "Bulb");
        CHECK(scene.lights[2].type == LightType::Point);
        checkValues(scene.lights[2].color, {1.0f, 1.0f, 1.0f});
        CHECK(scene.lights[2].intensity == doctest::Approx(1.0f));
    }
}

} // namespace

TEST_CASE("assets::computeBounds: the vertices that the indices of each part use")
{
    SceneMesh mesh;
    // The last vertex is far from the others, and no index names it.
    for (const std::array<f32, 3>& position :
         {std::array<f32, 3>{0.0f, 0.0f, 0.0f}, std::array<f32, 3>{1.0f, 0.0f, 0.0f},
          std::array<f32, 3>{0.0f, 2.0f, 0.0f}, std::array<f32, 3>{0.0f, 0.0f, -3.0f},
          std::array<f32, 3>{100.0f, 100.0f, 100.0f}})
    {
        MeshVertex vertex{};
        vertex.position = position;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    kay::assets::MeshPart part;
    CHECK(part.bounds.isEmpty());
    part.indexCount = 3;
    mesh.parts.push_back(part);
    part.firstIndex = 3;
    mesh.parts.push_back(part);
    CHECK(mesh.bounds.isEmpty());

    kay::assets::computeBounds(mesh);
    checkBounds(mesh.parts[0].bounds, Vec3(0.0f), Vec3(1.0f, 2.0f, 0.0f));
    checkBounds(mesh.parts[1].bounds, Vec3(0.0f, 0.0f, -3.0f), Vec3(0.0f, 2.0f, 0.0f));
    checkBounds(mesh.bounds, Vec3(0.0f, 0.0f, -3.0f), Vec3(1.0f, 2.0f, 0.0f));

    // Computed again, the boxes are the new ones, not grown from the old.
    mesh.vertices[1].position = {0.5f, 0.0f, 0.0f};
    mesh.parts.pop_back();
    kay::assets::computeBounds(mesh);
    checkBounds(mesh.bounds, Vec3(0.0f), Vec3(0.5f, 2.0f, 0.0f));

    mesh.parts.clear();
    kay::assets::computeBounds(mesh);
    CHECK(mesh.bounds.isEmpty());
}

TEST_CASE("import::loadGltf: a .gltf with its buffer and images in separate files")
{
    const std::optional<SceneAsset> scene = loadQuietly(dataPath("scene.gltf"));
    REQUIRE(scene.has_value());
    checkTestScene(*scene);
}

TEST_CASE("import::loadGltf: the same scene from a .glb, with an image inside it")
{
    const std::optional<SceneAsset> scene = loadQuietly(dataPath("scene.glb"));
    REQUIRE(scene.has_value());
    checkTestScene(*scene);
}

TEST_CASE("import::loadGltf: an image that cannot be loaded leaves its texture slots empty")
{
    // The .gltf and its buffer without the images next to them.
    const ScratchDirectory scratch("kay-gltf-tests");
    copyDataFile("scene.gltf", scratch.path());
    copyDataFile("scene.bin", scratch.path());
    const std::optional<SceneAsset> scene = loadQuietly(scratch.path() / "scene.gltf");
    REQUIRE(scene.has_value());
    CHECK(scene->images.empty());
    REQUIRE(scene->materials.size() == 2);
    const Material& painted = scene->materials[0];
    for (const u32 texture : {painted.baseColorTexture, painted.metallicRoughnessTexture,
                              painted.normalTexture, painted.occlusionTexture, painted.emissiveTexture})
    {
        CHECK(texture == kNoIndex);
    }
    // The factors and everything else are still there.
    CHECK(painted.roughnessFactor == doctest::Approx(0.75f));
    CHECK(scene->meshes.size() == 2);
    CHECK(scene->nodes.size() == 5);
}

namespace
{

// The same scene: images with their pixels at every level, texture indices of the materials, meshes.
void checkSameScene(const SceneAsset& actual, const SceneAsset& expected)
{
    REQUIRE(actual.images.size() == expected.images.size());
    for (usize i = 0; i < expected.images.size(); ++i)
    {
        CAPTURE(i);
        CHECK(actual.images[i].name == expected.images[i].name);
        const kay::assets::Image& image = actual.images[i].image;
        const kay::assets::Image& reference = expected.images[i].image;
        CHECK(image.width == reference.width);
        CHECK(image.height == reference.height);
        CHECK(image.colorSpace == reference.colorSpace);
        CHECK(image.levels.size() == reference.levels.size());
        CHECK(image.pixels == reference.pixels);
    }
    REQUIRE(actual.materials.size() == expected.materials.size());
    for (usize i = 0; i < expected.materials.size(); ++i)
    {
        CAPTURE(i);
        const Material& material = actual.materials[i];
        const Material& reference = expected.materials[i];
        CHECK(material.baseColorTexture == reference.baseColorTexture);
        CHECK(material.metallicRoughnessTexture == reference.metallicRoughnessTexture);
        CHECK(material.normalTexture == reference.normalTexture);
        CHECK(material.occlusionTexture == reference.occlusionTexture);
        CHECK(material.emissiveTexture == reference.emissiveTexture);
    }
    REQUIRE(actual.meshes.size() == expected.meshes.size());
    for (usize i = 0; i < expected.meshes.size(); ++i)
    {
        CAPTURE(i);
        const SceneMesh& mesh = actual.meshes[i];
        const SceneMesh& reference = expected.meshes[i];
        CHECK(mesh.indices == reference.indices);
        REQUIRE(mesh.vertices.size() == reference.vertices.size());
        CHECK(std::memcmp(mesh.vertices.data(), reference.vertices.data(),
                          mesh.vertices.size() * sizeof(MeshVertex)) == 0);
    }
}

} // namespace

TEST_CASE("import::loadGltf: with a job system the images decode in parallel and the scene is the same")
{
    const ExpectedErrors expectedErrors;
    for (const char* file : {"scene.gltf", "scene.glb"})
    {
        CAPTURE(file);
        const std::optional<SceneAsset> serial = kay::import::loadGltf(dataPath(file));
        REQUIRE(serial.has_value());
        CHECK_FALSE(serial->images.empty());
        for (const u32 threads : {1u, 4u})
        {
            CAPTURE(threads);
            kay::JobSystemDesc desc;
            desc.threadCount = threads;
            std::optional<kay::JobSystem> jobs = kay::JobSystem::create(desc);
            REQUIRE(jobs.has_value());
            const std::optional<SceneAsset> parallel = kay::import::loadGltf(dataPath(file), &*jobs);
            REQUIRE(parallel.has_value());
            checkSameScene(*parallel, *serial);
        }
    }
    // Without the images next to the .gltf: every texture slot stays empty in parallel too.
    const ScratchDirectory scratch("kay-gltf-tests");
    copyDataFile("scene.gltf", scratch.path());
    copyDataFile("scene.bin", scratch.path());
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create();
    REQUIRE(jobs.has_value());
    const std::optional<SceneAsset> missing = kay::import::loadGltf(scratch.path() / "scene.gltf", &*jobs);
    REQUIRE(missing.has_value());
    CHECK(missing->images.empty());
    for (const Material& material : missing->materials)
    {
        for (const u32 texture :
             {material.baseColorTexture, material.metallicRoughnessTexture, material.normalTexture,
              material.occlusionTexture, material.emissiveTexture})
        {
            CHECK(texture == kNoIndex);
        }
    }
}

TEST_CASE("import::readGltf: the scene with its images as their files have them, and the files it needs")
{
    const ExpectedErrors expectedErrors;
    for (const std::string_view name : {"scene.gltf", "scene.glb"})
    {
        CAPTURE(name);
        const std::optional<SceneAsset> loaded = loadQuietly(dataPath(name));
        const std::optional<kay::import::GltfFile> read = kay::import::readGltf(dataPath(name));
        REQUIRE(loaded.has_value());
        REQUIRE(read.has_value());
        CHECK(read->complete);
        CHECK(read->asset.nodes.size() == loaded->nodes.size());
        CHECK(read->asset.materials.size() == loaded->materials.size());
        REQUIRE(read->asset.meshes.size() == loaded->meshes.size());
        for (usize i = 0; i < loaded->meshes.size(); ++i)
        {
            CHECK((read->asset.meshes[i].indices == loaded->meshes[i].indices));
        }

        // Each image decodes to the one that loadGltf gives.
        REQUIRE(read->images.size() == loaded->images.size());
        for (usize i = 0; i < loaded->images.size(); ++i)
        {
            CAPTURE(i);
            const kay::import::EncodedImage& encoded = read->images[i];
            CHECK(encoded.name == loaded->images[i].name);
            kay::assets::ImageLoadOptions options;
            options.colorSpace = kay::import::colorSpaceOf(encoded.use);
            const std::optional<kay::assets::Image> image =
                kay::import::decodeImage(encoded.bytes, encoded.name, options);
            REQUIRE(image.has_value());
            CHECK((image->colorSpace == loaded->images[i].image.colorSpace));
            CHECK((image->pixels == loaded->images[i].image.pixels));
        }
        // What the materials read in each one. The checker is a base color, cut where its alpha is below 0.3,
        // and an emissive color too, which has no use for the alpha: the image keeps it. The second is the
        // roughness and the occlusion of the same material.
        REQUIRE(read->images.size() == 3);
        CHECK((read->images[0].use == TextureUse::ColorAndAlpha));
        CHECK(read->images[0].alphaCutoff == doctest::Approx(0.3f));
        CHECK((read->images[1].use == TextureUse::Data));
        CHECK(read->images[1].alphaCutoff == 0.0f);
        CHECK((read->images[2].use == TextureUse::Normals));
        const bool separate = name == "scene.gltf";
        const auto depends = [&](std::string_view file)
        {
            return std::ranges::count(read->dependencies, std::filesystem::path(file)) == 1;
        };
        CHECK(depends("scene.bin") == separate);
        CHECK(depends("rgba_2x2.png") == separate);
    }
}

TEST_CASE("import::readGltf: a file that is not there makes the scene incomplete, and is still one it needs")
{
    const ScratchDirectory scratch("kay-gltf");
    std::error_code error;
    for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png"})
    {
        REQUIRE(std::filesystem::copy_file(dataPath(name), scratch.path() / name, error));
    }
    const ExpectedErrors expectedErrors;
    const std::optional<kay::import::GltfFile> read = kay::import::readGltf(scratch.path() / "scene.gltf");
    REQUIRE(read.has_value());
    CHECK_FALSE(read->complete);
    CHECK(std::ranges::count(read->dependencies, std::filesystem::path("orange_16x8.jpg")) == 1);
    CHECK_FALSE(kay::import::readGltf(scratch.path() / "missing.gltf").has_value());
}

TEST_CASE("import::loadGltf: names and image files that the JSON writes with escapes")
{
    const ScratchDirectory scratch("kay-gltf-tests");
    std::error_code error;
    REQUIRE(std::filesystem::copy_file(
        dataPath("rgba_2x2.png"), scratch.path() / std::filesystem::path(u8"caff\u00e8 nero.png"), error));
    const std::string text = R"({
        "asset": {"version": "2.0"},
        "images": [{"uri": "caff\u00e8%20nero.png"}],
        "textures": [{"source": 0}],
        "materials": [{"name": "A \"large\" cup",
                       "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "nodes": [{"name": "Caff\u00e8 \\ t\u00e8"}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
    REQUIRE(kay::writeBinaryFile(scratch.path() / "names.gltf", std::as_bytes(std::span(text))));
    const std::optional<SceneAsset> scene = kay::import::loadGltf(scratch.path() / "names.gltf");
    REQUIRE(scene.has_value());
    REQUIRE(scene->nodes.size() == 1);
    CHECK(scene->nodes[0].name == "Caff\u00e8 \\ t\u00e8");
    REQUIRE(scene->materials.size() == 1);
    CHECK(scene->materials[0].name == "A \"large\" cup");
    CHECK(scene->materials[0].baseColorTexture == 0);
    REQUIRE(scene->images.size() == 1);
    CHECK(scene->images[0].image.width == 2);
}

TEST_CASE("import::loadGltf: a BLEND material that lets nothing be seen through is opaque")
{
    const ScratchDirectory scratch("kay-gltf-tests");
    for (const std::string_view name : {"rgba_2x2.png", "opaque_rgba_2x1.png", "orange_16x8.jpg"})
    {
        copyDataFile(name, scratch.path());
    }
    const std::string text = R"({
        "asset": {"version": "2.0"},
        "images": [{"uri": "rgba_2x2.png"}, {"uri": "opaque_rgba_2x1.png"}, {"uri": "orange_16x8.jpg"}],
        "textures": [{"source": 0}, {"source": 1}, {"source": 2}],
        "materials": [
            {"alphaMode": "BLEND"},
            {"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 0.5]}},
            {"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}},
            {"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}},
            {"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorTexture": {"index": 2}}},
            {"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorTexture": {"index": 2},
                                                            "baseColorFactor": [1, 1, 1, 0.5]}},
            {"alphaMode": "OPAQUE", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 0.5]}}]
    })";
    const std::filesystem::path path = scratch.path() / "blend.gltf";
    REQUIRE(kay::writeBinaryFile(path, std::as_bytes(std::span(text))));
    const std::array<AlphaMode, 7> expected = {AlphaMode::Opaque, AlphaMode::Blend,  AlphaMode::Blend,
                                               AlphaMode::Opaque, AlphaMode::Opaque, AlphaMode::Blend,
                                               AlphaMode::Opaque};
    const std::optional<SceneAsset> scene = kay::import::loadGltf(path);
    const std::optional<kay::import::GltfFile> file = kay::import::readGltf(path);
    REQUIRE(scene.has_value());
    REQUIRE(file.has_value());
    REQUIRE(scene->materials.size() == expected.size());
    REQUIRE(file->asset.materials.size() == expected.size());
    for (usize i = 0; i < expected.size(); ++i)
    {
        CAPTURE(i);
        CHECK((scene->materials[i].alphaMode == expected[i]));
        CHECK((file->asset.materials[i].alphaMode == expected[i]));
    }
    // Nobody reads the alpha of an image that only opaque materials use; that of the last one, a transparent
    // material reads.
    REQUIRE(file->images.size() == 3);
    CHECK((file->images[0].use == TextureUse::ColorAndAlpha));
    CHECK((file->images[1].use == TextureUse::Color));
    CHECK((file->images[2].use == TextureUse::ColorAndAlpha));
}

TEST_CASE("import::loadGltf: the second uvs, when all the parts of a mesh have them")
{
    // Three positions, then three uvs: a primitive with them, and a mesh where another has none.
    const ScratchDirectory scratch("kay-gltf-tests");
    const std::array<f32, 15> numbers = {0.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 0.0f, 1.0f,
                                         0.0f, 0.0f, 0.5f, 0.25f, 0.5f, 0.0f, 1.0f};
    REQUIRE(kay::writeBinaryFile(scratch.path() / "uvs.bin", std::as_bytes(std::span(numbers))));
    const std::string text = R"({
        "asset": {"version": "2.0"},
        "buffers": [{"uri": "uvs.bin", "byteLength": 60}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 24}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]},
                      {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC2"}],
        "meshes": [{"name": "All", "primitives": [
                       {"attributes": {"POSITION": 0, "TEXCOORD_0": 1, "TEXCOORD_1": 1}}]},
                   {"name": "Some", "primitives": [
                       {"attributes": {"POSITION": 0, "TEXCOORD_0": 1, "TEXCOORD_1": 1}},
                       {"attributes": {"POSITION": 0}}]}]
    })";
    REQUIRE(kay::writeBinaryFile(scratch.path() / "uvs.gltf", std::as_bytes(std::span(text))));
    const std::optional<SceneAsset> scene = kay::import::loadGltf(scratch.path() / "uvs.gltf");
    REQUIRE(scene.has_value());
    REQUIRE(scene->meshes.size() == 2);
    const SceneMesh& all = scene->meshes[0];
    REQUIRE(all.secondUvs.size() == all.vertices.size());
    for (usize i = 0; i < all.vertices.size(); ++i)
    {
        CHECK((all.secondUvs[i] == all.vertices[i].uv));
    }
    CHECK(scene->meshes[1].vertices.size() == 6);
    CHECK(scene->meshes[1].secondUvs.empty());
}

TEST_CASE("import::loadGltf: files that cannot be loaded give nothing")
{
    const ExpectedErrors expectedErrors;
    SUBCASE("a file that does not exist")
    {
        CHECK_FALSE(kay::import::loadGltf(dataPath("no_such_scene.gltf")).has_value());
    }
    SUBCASE("a .gltf whose buffer is missing")
    {
        const ScratchDirectory scratch("kay-gltf-tests");
        copyDataFile("scene.gltf", scratch.path());
        CHECK_FALSE(kay::import::loadGltf(scratch.path() / "scene.gltf").has_value());
    }
    SUBCASE("a file that is not glTF")
    {
        const ScratchDirectory scratch("kay-gltf-tests");
        const std::string text = "{ this is not JSON";
        REQUIRE(kay::writeBinaryFile(scratch.path() / "broken.gltf", std::as_bytes(std::span(text))));
        CHECK_FALSE(kay::import::loadGltf(scratch.path() / "broken.gltf").has_value());
        // An image is not glTF either.
        CHECK_FALSE(kay::import::loadGltf(dataPath("rgba_2x2.png")).has_value());
    }
    SUBCASE("a file that requires an extension the engine does not read")
    {
        CHECK_FALSE(kay::import::loadGltf(dataPath("requires_draco.gltf")).has_value());
    }
}

TEST_CASE("assets::systemMemoryBytes: the lists of an asset, its pixels and its vertices")
{
    SceneAsset asset;
    CHECK(kay::assets::systemMemoryBytes(asset) == 0u);
    asset.meshes.emplace_back().vertices.resize(1000);
    asset.images.emplace_back().image.pixels.resize(5000);
    const kay::u64 expected = asset.meshes.capacity() * sizeof(SceneMesh) +
                              asset.meshes[0].vertices.capacity() * sizeof(MeshVertex) +
                              asset.images.capacity() * sizeof(kay::assets::SceneImage) +
                              asset.images[0].image.pixels.capacity();
    CHECK(kay::assets::systemMemoryBytes(asset) == expected);
}
