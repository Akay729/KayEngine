// SPDX-License-Identifier: MIT
// The sphere grid (assets::makeSphereGrid) drawn by the Renderer, from the mesh and the materials to hdr,
// against the BRDF of glTF computed on the CPU (BrdfReference.h): spheres of varying roughness and metallic
// factor come out right. One directional light shines from the camera, and nothing else: no ambient light.
// What the CPU knows of a pixel comes from the scene alone, not from the G-buffer: the point of the mesh that
// its ray meets, whose normal is the direction from the center of the sphere.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "BrdfReference.h"
#include "kay/assets/SceneAsset.h"
#include "kay/assets/SphereGrid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::i32;
using kay::u16;
using kay::u32;
using kay::usize;
using kay::assets::kSphereGridSide;
using kay::assets::kSphereGridSpacing;
using kay::assets::SceneAsset;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::GraphTexture;
using kay::render::Renderer;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
using kay::render::RenderView;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::TextureUsage;
using kay::tests::brdf::DVec3;
namespace brdf = kay::tests::brdf;

// The image holds the grid and nothing more: an odd number of pixels for each sphere, so that one of them
// looks at its center. The sphere's radius is 25 pixels.
constexpr u32 kCell = 63;
constexpr u32 kSize = kCell * kSphereGridSide;
// The camera is far away, so that its rays are parallel to the light's: every sphere has its highlight in the
// middle.
constexpr f32 kCameraDistance = 600.0f;
constexpr f32 kIlluminance = 10.0f; // lux

using Color = std::array<f32, 3>;

// The grid seen from its front by the camera and lit by one light: what the Renderer draws and what the CPU
// expects.
struct Grid
{
    SceneAsset asset = kay::assets::makeSphereGrid();
    RenderView view;
    std::vector<Color> hdr; // row by row, from the top

    [[nodiscard]] const Color& at(u32 x, u32 y) const { return hdr[usize{y} * kSize + x]; }
};

// The pixel at the center of the sphere of a column (from the left) and a row (from the bottom).
struct Pixel
{
    u32 x = 0;
    u32 y = 0;
};
[[nodiscard]] Pixel centerOf(u32 column, u32 row)
{
    return {column * kCell + kCell / 2, (kSphereGridSide - 1 - row) * kCell + kCell / 2};
}

// tan(fov / 2): the grid's half side over its distance.
[[nodiscard]] double halfSide()
{
    return static_cast<double>(kSphereGridSpacing) * kSphereGridSide / 2.0 /
           static_cast<double>(kCameraDistance);
}

// Draws the grid's spheres with the Renderer and reads hdr back.
[[nodiscard]] Grid drawGrid()
{
    Grid grid;
    kay::rhi::DeviceDesc deviceDesc;
    deviceDesc.applicationName = "kay-tests";
    std::optional<Device> device = Device::create(deviceDesc);
    REQUIRE(device.has_value());
    kay::render::GpuAssets assets(*device);
    const std::optional<u32> firstMesh = assets.addAsset(grid.asset);
    REQUIRE(firstMesh.has_value());

    grid.view.camera.position = Vec3(0.0f, 0.0f, kCameraDistance);
    grid.view.camera.view = kay::math::lookAt(grid.view.camera.position, Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
    grid.view.camera.nearPlane = 0.1f;
    grid.view.camera.projection =
        kay::math::perspectiveReverseZ(2.0f * static_cast<f32>(std::atan(halfSide())), 1.0f, 0.1f);
    for (const kay::assets::Node& node : grid.asset.nodes)
    {
        if (node.mesh != kay::assets::kNoIndex)
        {
            // The nodes only move their spheres.
            const Vec3 position(node.worldTransform[12], node.worldTransform[13], node.worldTransform[14]);
            grid.view.instances.push_back(
                kay::render::RenderInstance{*firstMesh + node.mesh, glm::translate(Mat4(1.0f), position)});
        }
    }
    kay::render::RenderLight light;
    light.type = kay::assets::LightType::Directional;
    light.direction = Vec3(0.0f, 0.0f, -1.0f);
    light.intensity = kIlluminance;
    grid.view.lights.push_back(light);

    kay::render::RendererDesc rendererDesc;
    rendererDesc.shaderFolder = KAY_SHADER_DIR;
    rendererDesc.outputFormat = kay::rhi::Format::Rgba8Srgb;
    rendererDesc.extraUsage = TextureUsage::CopySource;
    std::optional<Renderer> renderer = Renderer::create(*device, rendererDesc);
    REQUIRE(renderer.has_value());
    RenderSettings settings;
    renderer->declarePasses(settings);
    settings.setPassEnabled(kay::render::AmbientOcclusionPass::kName, false);
    settings.ambientLuminance = 0.0f;
    settings.exposure.mode = kay::render::ExposureMode::Manual;
    settings.tonemapper = kay::render::Tonemapper::None;
    // Exact pixels: without the jitter and the blending of the TAA.
    settings.antiAliasing = kay::render::AntiAliasing::None;

    TexturePool pool(*device);
    RenderGraph graph;
    const GraphTexture output = graph.createTexture(
        {kSize, kSize, kay::rhi::Format::Rgba8Srgb, TextureUsage::CopySource, "test: output"});
    const std::optional<kay::render::FrameResult> frame =
        renderer->addFrame(graph, {output, {kSize, kSize}}, grid.view, assets, settings);
    REQUIRE(frame.has_value());
    bool executed = false;
    REQUIRE(
        device->submitImmediate([&](CommandList& commands) { executed = graph.execute(pool, commands); }));
    REQUIRE(executed);
    CHECK(renderer->drawCount() == kSphereGridSide * kSphereGridSide);
    CHECK(renderer->shadedLightCount() == 1);

    const std::optional<std::vector<std::byte>> bytes = device->readTexture(graph.texture(frame->image), 0);
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() == usize{kSize} * kSize * 8);
    grid.hdr.resize(usize{kSize} * kSize);
    for (usize i = 0; i < grid.hdr.size(); ++i)
    {
        std::array<u16, 4> halves{};
        std::memcpy(halves.data(), bytes->data() + i * 8, 8);
        for (usize channel = 0; channel < 3; ++channel)
        {
            grid.hdr[i][channel] = kay::math::halfToFloat(halves[channel]);
        }
    }
    CHECK(device->validationMessageCount() == 0u);
    CHECK(device->loaderMessageCount() == 0u);
    CHECK(device->memoryBudgetOverruns() == 0u);
    return grid;
}

// Where the ray from `origin` along `direction` first meets the triangles of `mesh` moved by `center`, as its
// distance; nullopt when it misses them (Möller and Trumbore).
[[nodiscard]] std::optional<double> hitDistance(const kay::assets::SceneMesh& mesh, const DVec3& center,
                                                const DVec3& origin, const DVec3& direction)
{
    const auto corner = [&mesh, &center](usize index)
    {
        const std::array<f32, 3>& position = mesh.vertices[mesh.indices[index]].position;
        return center + DVec3(static_cast<double>(position[0]), static_cast<double>(position[1]),
                              static_cast<double>(position[2]));
    };
    double nearest = std::numeric_limits<double>::infinity();
    for (usize first = 0; first < mesh.indices.size(); first += 3)
    {
        const DVec3 a = corner(first);
        const DVec3 ab = corner(first + 1) - a;
        const DVec3 ac = corner(first + 2) - a;
        const DVec3 p = glm::cross(direction, ac);
        const double determinant = glm::dot(ab, p);
        if (determinant <= 0.0)
        {
            continue; // seen from behind
        }
        const DVec3 toOrigin = origin - a;
        const DVec3 q = glm::cross(toOrigin, ab);
        const double u = glm::dot(toOrigin, p) / determinant;
        const double v = glm::dot(direction, q) / determinant;
        const double distance = glm::dot(ac, q) / determinant;
        // The ray of a center pixel can pass through a vertex: the edges belong to both sides.
        if (u >= -1e-9 && v >= -1e-9 && u + v <= 1.0 + 1e-9 && distance > 0.0)
        {
            nearest = std::min(nearest, distance);
        }
    }
    return std::isfinite(nearest) ? std::optional(nearest) : std::nullopt;
}

// The light the sphere of a column and a row sends to the pixel, from its material, the light and the mesh.
[[nodiscard]] DVec3 expectedAt(const Grid& grid, u32 column, u32 row, const Pixel& pixel)
{
    const u32 index = row * kSphereGridSide + column;
    const std::array<f32, 16>& world = grid.asset.nodes[index].worldTransform;
    const DVec3 center(static_cast<double>(world[12]), static_cast<double>(world[13]),
                       static_cast<double>(world[14]));
    const DVec3 camera(grid.view.camera.position);
    const DVec3 direction = glm::normalize(DVec3(((pixel.x + 0.5) / kSize * 2.0 - 1.0) * halfSide(),
                                                 (1.0 - (pixel.y + 0.5) / kSize * 2.0) * halfSide(), -1.0));
    const std::optional<double> distance = hitDistance(grid.asset.meshes[index], center, camera, direction);
    REQUIRE(distance.has_value());
    const DVec3 position = camera + direction * *distance;
    // The normals of the vertices are the directions from the center: so is the one interpolated among them.
    const DVec3 normal = glm::normalize(position - center);

    const kay::assets::Material& material = grid.asset.materials[index];
    const DVec3 baseColor(static_cast<double>(material.baseColorFactor[0]),
                          static_cast<double>(material.baseColorFactor[1]),
                          static_cast<double>(material.baseColorFactor[2]));
    return brdf::lightRadiance(brdf::material(baseColor, static_cast<double>(material.metallicFactor),
                                              static_cast<double>(material.roughnessFactor)),
                               grid.view.lights.front(), position, normal, -direction);
}

} // namespace

TEST_CASE("assets::makeSphereGrid: rougher to the right, more metallic to the top, and two lights")
{
    const SceneAsset grid = kay::assets::makeSphereGrid();
    constexpr u32 kCount = kSphereGridSide * kSphereGridSide;
    REQUIRE(grid.meshes.size() == kCount);
    REQUIRE(grid.materials.size() == kCount);
    REQUIRE(grid.nodes.size() == kCount + 2);
    for (u32 index = 0; index < kCount; ++index)
    {
        CAPTURE(index);
        const u32 column = index % kSphereGridSide;
        const u32 row = index / kSphereGridSide;
        const kay::assets::Node& node = grid.nodes[index];
        REQUIRE(node.mesh == index);
        REQUIRE(grid.meshes[index].parts.size() == 1);
        REQUIRE(grid.meshes[index].parts.front().material == index);
        // A part without a box is always drawn: no image shows that it is missing.
        kay::assets::SceneMesh measured = grid.meshes[index];
        kay::assets::computeBounds(measured);
        REQUIRE_FALSE(measured.bounds.isEmpty());
        CHECK((grid.meshes[index].bounds == measured.bounds));
        CHECK((grid.meshes[index].parts.front().bounds == measured.parts.front().bounds));
        CHECK(node.worldTransform == node.localTransform);
        CHECK(node.worldTransform[12] ==
              doctest::Approx((static_cast<f32>(column) - 3.0f) * kSphereGridSpacing));
        CHECK(node.worldTransform[13] ==
              doctest::Approx((static_cast<f32>(row) - 3.0f) * kSphereGridSpacing));
        const kay::assets::Material& material = grid.materials[index];
        CHECK(material.roughnessFactor == doctest::Approx(0.2f + 0.8f * static_cast<f32>(column) / 6.0f));
        // The steps of 8 bits nearest to the sixths.
        CHECK(std::abs(material.metallicFactor - static_cast<f32>(row) / 6.0f) <= 0.5f / 255.0f + 1e-6f);
        for (const f32 factor : {material.roughnessFactor, material.metallicFactor})
        {
            CHECK(std::abs(factor * 255.0f - std::round(factor * 255.0f)) < 1e-3f);
        }
    }
    REQUIRE(grid.lights.size() == 2);
    CHECK((grid.lights[0].type == kay::assets::LightType::Directional));
    CHECK((grid.lights[1].type == kay::assets::LightType::Point));
    CHECK(grid.nodes[kCount].light == 0);
    CHECK(grid.nodes[kCount + 1].light == 1);
    CHECK(grid.nodes[kCount + 1].worldTransform[12] > 3.0f * kSphereGridSpacing); // on the right
    CHECK(grid.nodes[kCount + 1].worldTransform[14] > 0.0f);                      // and in front
}

TEST_CASE("render::Renderer: the sphere grid is lit as the BRDF says")
{
    const Grid grid = drawGrid();
    // The middle of each sphere, where the highlight is, and points all around it, the last ones near the
    // edge: there the normal is about 23, 37 and 64 degrees away from the light.
    constexpr std::array<std::array<i32, 2>, 10> kOffsets = {
        {{0, 0}, {10, 0}, {0, 10}, {-15, 0}, {0, -15}, {7, 7}, {-11, 11}, {16, 16}, {-16, -16}, {16, -16}}};
    double largestError = 0.0;
    for (u32 row = 0; row < kSphereGridSide; ++row)
    {
        for (u32 column = 0; column < kSphereGridSide; ++column)
        {
            const Pixel center = centerOf(column, row);
            for (const std::array<i32, 2>& offset : kOffsets)
            {
                const Pixel pixel{static_cast<u32>(static_cast<i32>(center.x) + offset[0]),
                                  static_cast<u32>(static_cast<i32>(center.y) + offset[1])};
                const DVec3 expected = expectedAt(grid, column, row, pixel);
                const Color& actual = grid.at(pixel.x, pixel.y);
                for (usize channel = 0; channel < 3; ++channel)
                {
                    const double value = static_cast<double>(actual[channel]);
                    const double wanted = expected[static_cast<glm::length_t>(channel)];
                    REQUIRE(wanted > 0.0);
                    const double error = std::abs(value / wanted - 1.0);
                    largestError = std::max(largestError, error);
                    if (error > 0.02)
                    {
                        CAPTURE(row);
                        CAPTURE(column);
                        CAPTURE(offset[0]);
                        CAPTURE(offset[1]);
                        CAPTURE(channel);
                        CHECK(value == doctest::Approx(wanted).epsilon(0.02));
                    }
                }
            }
        }
    }
    CHECK(largestError <= 0.02);
    // Between the spheres there is only the black background.
    CHECK((grid.at(0, 0) == Color{0.0f, 0.0f, 0.0f}));
}

TEST_CASE("render::Renderer: the highlights of the sphere grid fade with the roughness, the metals have no "
          "diffuse light")
{
    const Grid grid = drawGrid();
    // The middle of a sphere, where the normal is within 40 degrees of the light. Near the outline the camera
    // grazes the surface, and the roughest metals are as bright there as in the middle, or brighter.
    constexpr u32 kMiddle = 11;
    for (u32 row = 0; row < kSphereGridSide; ++row)
    {
        CAPTURE(row);
        f32 previous = std::numeric_limits<f32>::infinity();
        for (u32 column = 0; column < kSphereGridSide; ++column)
        {
            CAPTURE(column);
            const Pixel center = centerOf(column, row);
            const f32 peak = grid.at(center.x, center.y)[0];
            f32 brightest = 0.0f;
            for (u32 y = center.y - kMiddle; y <= center.y + kMiddle; ++y)
            {
                for (u32 x = center.x - kMiddle; x <= center.x + kMiddle; ++x)
                {
                    brightest = std::max(brightest, grid.at(x, y)[0]);
                }
            }
            // The highlight is toward the light, and each column's is weaker than the one before.
            CHECK(brightest <= peak * 1.005f);
            CHECK(peak < previous);
            previous = peak;
        }
    }

    // The smoothest spheres, away from the highlight: the dielectric sends back the light it scatters, the
    // metal almost nothing.
    const Pixel dielectric = centerOf(0, 0);
    const Pixel metal = centerOf(0, kSphereGridSide - 1);
    const Color& scattered = grid.at(dielectric.x + 16, dielectric.y + 16);
    const Color& reflected = grid.at(metal.x + 16, metal.y + 16);
    for (usize channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(reflected[channel] < 0.01f * scattered[channel]);
    }
    // The highlight of the dielectric is white, the metal's has the color of the material.
    const Color& white = grid.at(dielectric.x, dielectric.y);
    const Color& colored = grid.at(metal.x, metal.y);
    CHECK(white[2] > 0.8f * white[0]);
    CHECK(colored[2] / colored[0] ==
          doctest::Approx(kay::assets::kSphereGridBaseColor[2] / kay::assets::kSphereGridBaseColor[0])
              .epsilon(0.02));
}
