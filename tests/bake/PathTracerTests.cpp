// SPDX-License-Identifier: MIT
// The path tracer of the lightmaps against light that is known: a closed box where everything is uniform (the
// furnace), lamps and squares that a formula gives. On a GPU without ray queries the tests say so and check
// nothing.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/Image.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/Denoiser.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/bake/LightmapImage.h"
#include "kay/bake/PathTracer.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/render/GpuAssets.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"

using kay::f32;
using kay::f64;
using kay::u16;
using kay::u32;
using kay::u8;
using kay::usize;
using kay::assets::AlphaMode;
using kay::assets::BakeMode;
using kay::assets::Material;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::bake::LightmapImage;
using kay::bake::LightmapTexel;
using kay::bake::PathTracer;
using kay::bake::PathTracerSettings;
using kay::bake::ProbeLight;
using kay::bake::ProbePoint;
using kay::bake::StillScene;
using kay::bake::TexelLight;
using kay::math::kPi;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::RenderLight;

namespace
{

// nullopt, after a message, without a GPU that has ray queries.
[[nodiscard]] std::optional<kay::rhi::Device> createRayDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    desc.rayQueries = true;
    std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
    REQUIRE(device.has_value());
    if (!device->rayQueriesSupported())
    {
        MESSAGE("no ray queries on " << device->gpuInfo().name << ": nothing is checked");
        return std::nullopt;
    }
    return device;
}

// A parallelogram from `corner`, with its front on the side of cross(along, up), in a part of its own.
void addQuad(SceneMesh& mesh, const Vec3& corner, const Vec3& along, const Vec3& up, u32 material)
{
    const Vec3 normal = glm::normalize(glm::cross(along, up));
    const auto first = static_cast<u32>(mesh.vertices.size());
    for (const auto& [u, v] : {std::pair{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}})
    {
        const Vec3 position = corner + along * u + up * v;
        MeshVertex& vertex = mesh.vertices.emplace_back();
        vertex.position = {position.x, position.y, position.z};
        vertex.normal = {normal.x, normal.y, normal.z};
        vertex.uv = {u, v};
    }
    MeshPart& part = mesh.parts.emplace_back();
    part.firstIndex = static_cast<u32>(mesh.indices.size());
    part.indexCount = 6;
    part.material = material;
    for (const u32 index : {0u, 1u, 2u, 0u, 2u, 3u})
    {
        mesh.indices.push_back(first + index);
    }
}

// The inside of a box from -half to half.
void addRoom(SceneMesh& mesh, const Vec3& half, u32 material)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        for (const f32 side : {-1.0f, 1.0f})
        {
            Vec3 corner = -half;
            corner[axis] = half[axis] * side;
            Vec3 first(0.0f);
            Vec3 second(0.0f);
            first[(axis + 1) % 3] = half[(axis + 1) % 3] * 2.0f;
            second[(axis + 2) % 3] = half[(axis + 2) % 3] * 2.0f;
            // cross(first, second) is the positive direction of the axis: inside, on the negative side.
            addQuad(mesh, corner, side < 0.0f ? first : second, side < 0.0f ? second : first, material);
        }
    }
}

[[nodiscard]] Material colored(const Vec3& color, const Vec3& emitted = Vec3(0.0f))
{
    Material material;
    material.baseColorFactor = {color.x, color.y, color.z, 1.0f};
    material.emissiveFactor = {emitted.x, emitted.y, emitted.z};
    return material;
}

// An asset of one mesh, in one node.
struct Model
{
    SceneAsset asset;

    explicit Model(std::vector<Material> materials)
    {
        asset.materials = std::move(materials);
        asset.meshes.emplace_back();
        asset.nodes.emplace_back().mesh = 0;
        const Mat4 identity(1.0f);
        std::copy_n(&identity[0][0], 16, asset.nodes[0].worldTransform.begin());
    }
    [[nodiscard]] SceneMesh& mesh() { return asset.meshes[0]; }
};

[[nodiscard]] LightmapTexel texelAt(const Vec3& position, const Vec3& normal, u16 x = 0, u16 y = 0)
{
    LightmapTexel texel;
    texel.position = position;
    texel.normal = kay::bake::packNormal(normal);
    texel.geometricNormal = texel.normal;
    texel.x = x;
    texel.y = y;
    texel.coverage = 65535;
    return texel;
}

// As many texels as side x side, all in the same place: each with its own samples.
[[nodiscard]] std::vector<LightmapTexel> texelsAt(const Vec3& position, const Vec3& normal, u16 side)
{
    std::vector<LightmapTexel> texels;
    for (u16 y = 0; y < side; ++y)
    {
        for (u16 x = 0; x < side; ++x)
        {
            texels.push_back(texelAt(position, normal, x, y));
        }
    }
    return texels;
}

struct Work
{
    std::vector<RenderLight> lights;
    std::vector<LightmapTexel> texels; // for lightOf
    std::vector<ProbePoint> probes;    // for probesOf
    PathTracerSettings settings;
    Mat4 world{1.0f}; // of the model
    bool emits = true;
    u32 samples = 1;
    u32 raysPerDispatch = 1u << 20;
};

// Calls `read` with the path tracer once all the light is there: that of the texels, or that of the probes if
// there are any.
template <typename Read>
[[nodiscard]] auto traced(kay::rhi::Device& device, const SceneAsset& asset, const Work& work,
                          const Read& read)
{
    const auto shader = kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "path_tracer.spv");
    REQUIRE(shader.has_value());
    kay::render::GpuAssetsDesc assetsDesc;
    assetsDesc.rayGeometry = true;
    kay::render::GpuAssets assets(device, assetsDesc);
    const std::optional<u32> firstMesh = assets.addAsset(asset);
    REQUIRE(firstMesh.has_value());
    StillScene scene;
    scene.instances.push_back({*firstMesh, work.world, work.emits});
    scene.lights = work.lights;
    kay::bake::PathTracerDesc desc;
    desc.shader = *shader;
    desc.settings = work.settings;
    std::optional<PathTracer> tracer = PathTracer::create(device, desc, assets, scene);
    REQUIRE(tracer.has_value());
    REQUIRE((work.probes.empty() ? tracer->begin(work.texels) : tracer->beginProbes(work.probes)));
    while (!tracer->isDone(work.samples))
    {
        REQUIRE(device.submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                for (int i = 0; i < 16; ++i)
                {
                    tracer->record(commands, work.samples, work.raysPerDispatch);
                }
            }));
    }
    auto light = read(*tracer);
    REQUIRE(light.has_value());
    REQUIRE(light->size() == (work.probes.empty() ? work.texels.size() : work.probes.size()));
    return std::move(*light);
}

[[nodiscard]] std::vector<TexelLight> lightOf(kay::rhi::Device& device, const SceneAsset& asset,
                                              const Work& work)
{
    return traced(device, asset, work, [](PathTracer& tracer) { return tracer.readLight(); });
}

[[nodiscard]] std::vector<ProbeLight> probesOf(kay::rhi::Device& device, const SceneAsset& asset,
                                               const Work& work)
{
    return traced(device, asset, work, [](PathTracer& tracer) { return tracer.readProbes(); });
}

// The six sides of a box, then two that look across.
const std::array<Vec3, 8> kSides = {Vec3(1.0f, 0.0f, 0.0f),
                                    Vec3(-1.0f, 0.0f, 0.0f),
                                    Vec3(0.0f, 1.0f, 0.0f),
                                    Vec3(0.0f, -1.0f, 0.0f),
                                    Vec3(0.0f, 0.0f, 1.0f),
                                    Vec3(0.0f, 0.0f, -1.0f),
                                    glm::normalize(Vec3(1.0f, 2.0f, -1.0f)),
                                    glm::normalize(Vec3(-3.0f, 0.5f, 1.0f))};

void checkNoMessages(const kay::rhi::Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

// The illuminance that a large white floor gives a surface that looks down at it from 1 m, with a lamp of 1
// cd 2 m above the floor: the integral over the rings of the floor, of radius tan(t), of what each gets from
// the lamp and sends up.
[[nodiscard]] f64 fromLitFloor()
{
    constexpr int kSteps = 20000;
    const f64 step = f64{kPi} / 2.0 / kSteps;
    f64 sum = 0.0;
    for (int i = 0; i < kSteps; ++i)
    {
        const f64 r = std::tan((i + 0.5) * step);
        const f64 onFloor = 2.0 / std::pow(r * r + 4.0, 1.5); // I cos / d^2
        const f64 ring =
            2.0 * r * (1.0 + r * r) / ((1.0 + r * r) * (1.0 + r * r)); // 2 pi r dr cos^2 / (pi d^2)
        sum += onFloor * ring * step;
    }
    return sum;
}

// The illuminance, in lux, of a point below the center of a square that emits 1 cd/m² from `height` above it,
// with sides of 2 x `half`, parallel to the surface.
[[nodiscard]] f64 underSquare(f64 half, f64 height)
{
    const f64 x = half / height;
    const f64 root = std::sqrt(1.0 + x * x);
    // Four times the form factor of a quarter, seen from its corner.
    return f64{kPi} * 4.0 / (2.0 * f64{kPi}) * 2.0 * (x / root) * std::atan(x / root);
}

} // namespace

TEST_CASE("bake::PathTracer: in a uniform closed box the light is that of the furnace")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // Every surface reflects `albedo` and emits `emitted`: a path that meets D of them finds
    // emitted (1 + albedo + ... + albedo^(D - 1)).
    const Vec3 albedo(0.5f, 0.8f, 0.0f);
    const Vec3 emitted(1.0f, 0.25f, 3.0f);
    Model box({colored(albedo, emitted)});
    addRoom(box.mesh(), Vec3(2.0f, 1.5f, 3.0f), 0);
    for (const u32 bounces : {1u, 2u, 5u, 12u})
    {
        CAPTURE(bounces);
        Work work;
        work.texels = {texelAt({0.3f, -1.5f, 0.2f}, {0.0f, 1.0f, 0.0f}),
                       texelAt({-2.0f, 0.9f, 2.1f}, {1.0f, 0.0f, 0.0f}),
                       texelAt({1.0f, 1.0f, -3.0f}, {0.0f, 0.0f, 1.0f})};
        work.settings.bounces = bounces;
        work.settings.sureBounces = bounces;
        work.settings.sky = Vec3(1000.0f); // that no path sees
        work.samples = 16;
        for (const TexelLight& light : lightOf(*device, box.asset, work))
        {
            for (int c = 0; c < 3; ++c)
            {
                CAPTURE(c);
                const f64 rho = f64{albedo[c]};
                const f64 expected = f64{kPi} * f64{emitted[c]} *
                                     (1.0 - std::pow(rho, static_cast<f64>(bounces))) / (1.0 - rho);
                CHECK(f64{light.indirect[c]} == doctest::Approx(expected).epsilon(1e-4));
            }
            CHECK((light.direct == Vec3(0.0f)));
            CHECK(light.insideFraction == 0.0f);
        }
    }
    // With all the bounces, and the paths that end at random: the same on average.
    Work work;
    work.texels = texelsAt({0.3f, -1.5f, 0.2f}, {0.0f, 1.0f, 0.0f}, 48);
    work.samples = 64;
    Vec3 sum(0.0f);
    for (const TexelLight& light : lightOf(*device, box.asset, work))
    {
        sum += light.indirect / static_cast<f32>(work.texels.size());
    }
    for (int c = 0; c < 3; ++c)
    {
        CAPTURE(c);
        CHECK(sum[c] == doctest::Approx(kPi * emitted[c] / (1.0f - albedo[c])).epsilon(0.01));
    }
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: the light of a lamp is its intensity times the cosine over the distance squared")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model floor({colored(Vec3(0.5f))});
    addQuad(floor.mesh(), {-5.0f, 0.0f, 5.0f}, {10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -10.0f}, 0);
    // A screen over the half of the floor with x < -2, between it and the lamp.
    addQuad(floor.mesh(), {-4.0f, 0.5f, 5.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -10.0f}, 0);

    Work work;
    RenderLight& lamp = work.lights.emplace_back();
    lamp.position = Vec3(0.0f, 2.0f, 0.0f);
    lamp.color = Vec3(1.0f, 0.5f, 0.25f);
    lamp.intensity = 100.0f;
    lamp.bakeMode = BakeMode::Baked;
    work.texels = {texelAt(Vec3(0.0f), {0.0f, 1.0f, 0.0f}), texelAt({1.5f, 0.0f, -2.0f}, {0.0f, 1.0f, 0.0f}),
                   texelAt({-3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
                   // Turned away from the lamp, and nothing in front of it: outside is dark.
                   texelAt({0.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f})};
    work.samples = 4;
    {
        const std::vector<TexelLight> lights = lightOf(*device, floor.asset, work);
        for (usize i = 0; i < 2; ++i)
        {
            CAPTURE(i);
            const Vec3 offset = lamp.position - work.texels[i].position;
            const f32 distance = glm::length(offset);
            const f32 expected = 100.0f * (offset.y / distance) / (distance * distance);
            CHECK(lights[i].direct.x == doctest::Approx(expected));
            CHECK(lights[i].direct.y == doctest::Approx(expected * 0.5f));
            CHECK(lights[i].direct.z == doctest::Approx(expected * 0.25f));
            CHECK(glm::distance(lights[i].directDirection, offset / distance) < 1e-3f);
            // Nothing is above these points but the screen, which shows them its back: a path that meets
            // it first is inside something.
            CHECK((lights[i].indirect == Vec3(0.0f)));
        }
        CHECK((lights[2].direct == Vec3(0.0f))); // in the shadow of the screen
        CHECK((lights[3].direct == Vec3(0.0f)));
    }

    // A cone that lights the first point and not the second, and a sun.
    lamp.type = kay::assets::LightType::Spot;
    lamp.direction = Vec3(0.0f, -1.0f, 0.0f);
    lamp.innerConeAngle = 0.2f;
    lamp.outerConeAngle = 0.4f;
    RenderLight sun;
    sun.type = kay::assets::LightType::Directional;
    sun.direction = glm::normalize(Vec3(-1.0f, -1.0f, 0.0f));
    sun.intensity = 7.0f;
    sun.bakeMode = BakeMode::Baked;
    work.lights.push_back(sun);
    {
        const std::vector<TexelLight> lights = lightOf(*device, floor.asset, work);
        const f32 sunlight = 7.0f * std::sqrt(0.5f);
        CHECK(lights[0].direct.x == doctest::Approx(25.0f + sunlight));
        CHECK(lights[1].direct.x == doctest::Approx(sunlight));
        CHECK(lights[1].direct.z == doctest::Approx(sunlight));
        // Coming along (1, 1), the sun reaches x = -3 through x = -2.5 at the height of the screen.
        CHECK((lights[2].direct == Vec3(0.0f)));
    }
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a square that emits light gives what the formula says, and the noise goes down")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model lamp({colored(Vec3(0.0f), Vec3(10.0f))});
    addQuad(lamp.mesh(), {-1.0f, 2.0f, -1.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}, 0);
    const f64 expected = 10.0 * underSquare(1.0, 2.0);

    Work work;
    work.texels = texelsAt(Vec3(0.0f), {0.0f, 1.0f, 0.0f}, 32);
    work.settings.bounces = 1;
    std::vector<f64> errors;
    for (const u32 samples : {16u, 64u, 256u})
    {
        work.samples = samples;
        f64 sum = 0.0;
        f64 squares = 0.0;
        Vec3 direction(0.0f);
        for (const TexelLight& light : lightOf(*device, lamp.asset, work))
        {
            sum += f64{light.indirect.x};
            squares += (f64{light.indirect.x} - expected) * (f64{light.indirect.x} - expected);
            direction += light.indirectDirection;
        }
        const f64 count = static_cast<f64>(work.texels.size());
        errors.push_back(std::sqrt(squares / count));
        // The average of 1024 texels is as noisy as one with 1024 times the samples.
        CHECK(sum / count == doctest::Approx(expected).epsilon(0.24 / std::sqrt(samples)));
        CHECK(glm::normalize(direction).y > 0.999f);
    }
    MESSAGE("error of a texel with 16, 64 and 256 samples: " << errors[0] << ", " << errors[1] << ", "
                                                             << errors[2] << " lx of " << expected);
    // Four times the samples, half the error.
    CHECK(errors[0] / errors[1] == doctest::Approx(2.0).epsilon(0.15));
    CHECK(errors[1] / errors[2] == doctest::Approx(2.0).epsilon(0.15));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a small light that few paths find is as bright with few samples as with many")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model lamp({colored(Vec3(0.0f), Vec3(100.0f))});
    addQuad(lamp.mesh(), {-0.1f, 1.0f, -0.1f}, {0.2f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.2f}, 0);
    // Of one path, whose directions follow the cosine: that it meets the square.
    const f64 chance = underSquare(0.1, 1.0) / f64{kPi};

    constexpr u16 kSide = 64;
    Work work;
    work.texels = texelsAt(Vec3(0.0f), {0.0f, 1.0f, 0.0f}, kSide);
    work.settings.bounces = 1;
    for (const u32 samples : {16u, 256u})
    {
        CAPTURE(samples);
        work.samples = samples;
        const std::vector<TexelLight> lights = lightOf(*device, lamp.asset, work);
        f64 paths = 0.0;
        for (const TexelLight& light : lights)
        {
            paths += light.litPaths;
        }
        paths /= static_cast<f64>(lights.size());
        // The more they all find, the closer they are: a few hundred with 16 samples.
        const doctest::Approx expected = doctest::Approx(chance * samples).epsilon(0.48 / std::sqrt(samples));
        CHECK(paths == expected);

        // What the filters and the denoiser take for the light of the page: with 16 samples four texels out
        // of five have none, and without those the others would be five times as bright.
        const LightmapImage image = kay::bake::buildLightmapImage({kSide, kSide}, work.texels, lights);
        f64 sum = 0.0;
        u32 lit = 0;
        for (usize i = 0; i < image.light.size(); ++i)
        {
            if (image.states[i] == kay::bake::TexelState::Lit)
            {
                sum += f64{image.light[i].x};
                ++lit;
            }
        }
        CHECK(lit > 0.99 * static_cast<f64>(image.light.size()));
        CHECK(sum / lit / (100.0 * f64{kPi}) * samples == expected);
    }
    checkNoMessages(*device);
}

TEST_CASE(
    "bake::PathTracer: a lamp lights what it does not see, and its light is the same however it is split")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A floor under a lamp, and a texel that looks at the floor from above it, turned away from the lamp.
    Model floor({colored(Vec3(1.0f, 0.5f, 0.0f))});
    addQuad(floor.mesh(), {-50.0f, 0.0f, 50.0f}, {100.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -100.0f}, 0);
    Work work;
    // Two in the same place give as much as one: the choice between them is right on average.
    for (const f32 intensity : {30.0f, 70.0f})
    {
        RenderLight& lamp = work.lights.emplace_back();
        lamp.position = Vec3(0.0f, 2.0f, 0.0f);
        lamp.intensity = intensity;
    }
    work.texels = texelsAt({0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 48);
    work.samples = 64;
    work.settings.bounces = 3; // after the first there is only the dark outside
    const std::vector<TexelLight> whole = lightOf(*device, floor.asset, work);
    f64 sum = 0.0;
    f64 green = 0.0;
    for (const TexelLight& light : whole)
    {
        sum += f64{light.indirect.x};
        green += f64{light.indirect.y};
        CHECK(light.indirect.z == 0.0f);
        CHECK((light.direct == Vec3(0.0f)));
    }
    CHECK(sum / static_cast<f64>(whole.size()) == doctest::Approx(100.0 * fromLitFloor()).epsilon(0.01));
    CHECK(green / sum == doctest::Approx(0.5).epsilon(1e-4));

    // A few texels at a time, and those in another order: the same to the last bit.
    work.raysPerDispatch = 64 * 2 * 3 * 7;
    std::swap(work.texels.front(), work.texels.back());
    std::vector<TexelLight> split = lightOf(*device, floor.asset, work);
    std::swap(split.front(), split.back());
    usize different = 0;
    for (usize i = 0; i < whole.size(); ++i)
    {
        if (whole[i].indirect != split[i].indirect || whole[i].direct != split[i].direct ||
            whole[i].indirectDirection != split[i].indirectDirection)
        {
            ++different;
        }
    }
    CHECK(different == 0);
    // Another seed gives other samples.
    std::swap(work.texels.front(), work.texels.back());
    work.settings.seed = 2;
    CHECK((lightOf(*device, floor.asset, work)[0].indirect != whole[0].indirect));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: the shade around a lamp does not give its light a second time")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    std::vector<f64> averages;
    for (const bool hasShade : {false, true})
    {
        Model room({colored(Vec3(0.5f)), colored(Vec3(1.0f))});
        addRoom(room.mesh(), Vec3(2.0f, 1.5f, 2.0f), 0);
        if (hasShade)
        {
            // White, 3 cm above the lamp and looking at it: it would take a seventh of all the light.
            addQuad(room.mesh(), {-0.025f, 0.53f, -0.025f}, {0.05f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.05f}, 1);
        }
        Work work;
        RenderLight& lamp = work.lights.emplace_back();
        lamp.position = Vec3(0.0f, 0.5f, 0.0f);
        lamp.intensity = 100.0f;
        work.texels = texelsAt({0.5f, -1.5f, 0.2f}, {0.0f, 1.0f, 0.0f}, 48);
        work.samples = 64;
        f64 sum = 0.0;
        for (const TexelLight& light : lightOf(*device, room.asset, work))
        {
            sum += f64{light.indirect.x};
        }
        averages.push_back(sum / static_cast<f64>(work.texels.size()));
    }
    CAPTURE(averages[0]);
    CAPTURE(averages[1]);
    CHECK(averages[0] > 10.0);
    CHECK(averages[1] == doctest::Approx(averages[0]).epsilon(0.01));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: the mode of a lamp says whether what comes straight from it counts")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model room({colored(Vec3(0.5f))});
    addRoom(room.mesh(), Vec3(2.0f, 1.5f, 2.0f), 0);
    Work work;
    RenderLight& lamp = work.lights.emplace_back();
    lamp.position = Vec3(0.0f, 0.5f, 0.0f);
    lamp.intensity = 100.0f;
    work.texels = texelsAt({0.0f, -1.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, 4);
    work.samples = 8;
    const std::vector<TexelLight> mixed = lightOf(*device, room.asset, work);
    lamp.bakeMode = BakeMode::Baked;
    const std::vector<TexelLight> baked = lightOf(*device, room.asset, work);
    for (usize i = 0; i < mixed.size(); ++i)
    {
        CAPTURE(i);
        CHECK((mixed[i].direct == Vec3(0.0f)));
        CHECK(baked[i].direct.x == doctest::Approx(25.0f)); // 100 cd from 2 m
        CHECK(mixed[i].indirect.x > 0.0f);                  // the walls reflect it all the same
        CHECK((mixed[i].indirect == baked[i].indirect));
    }
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: what an object emits counts unless a lamp stands for it")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model room({colored(Vec3(0.5f), Vec3(3.0f))});
    addRoom(room.mesh(), Vec3(2.0f, 1.5f, 2.0f), 0);
    // And with a texture, white: it multiplies what is not there.
    std::vector<std::byte> pixels(4 * 4 * kay::assets::kImageBytesPerPixel, std::byte{255});
    kay::assets::SceneImage& image = room.asset.images.emplace_back();
    image.name = "test: white";
    image.image = kay::assets::imageFromPixels(4, 4, std::move(pixels), image.name);
    Work work;
    work.texels = {texelAt({0.0f, -1.5f, 0.0f}, {0.0f, 1.0f, 0.0f})};
    for (const u32 texture : {kay::assets::kNoIndex, 0u})
    {
        CAPTURE(texture);
        room.asset.materials[0].emissiveTexture = texture;
        work.emits = true;
        CHECK(lightOf(*device, room.asset, work)[0].indirect.x > 3.0f * kPi * 0.99f);
        work.emits = false;
        CHECK((lightOf(*device, room.asset, work)[0].indirect == Vec3(0.0f)));
    }
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: the holes of a mask and glass let the light through")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Material net = colored(Vec3(0.0f));
    net.alphaMode = AlphaMode::Mask;
    net.baseColorTexture = 0;
    Material glass = colored(Vec3(1.0f), Vec3(5.0f));
    glass.alphaMode = AlphaMode::Blend;
    Model model({net, glass});
    addQuad(model.mesh(), {-2.0f, 1.0f, 2.0f}, {4.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -4.0f}, 0);
    addQuad(model.mesh(), {-2.0f, 1.5f, 2.0f}, {4.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -4.0f}, 1);
    // The half with x < 0 is a hole.
    std::vector<std::byte> pixels(4 * kay::assets::kImageBytesPerPixel, std::byte{255});
    pixels[3] = std::byte{0};
    pixels[7] = std::byte{0};
    kay::assets::SceneImage& image = model.asset.images.emplace_back();
    image.name = "test: net";
    image.image = kay::assets::imageFromPixels(4, 1, std::move(pixels), image.name);

    Work work;
    RenderLight& sun = work.lights.emplace_back();
    sun.type = kay::assets::LightType::Directional;
    sun.direction = Vec3(0.0f, -1.0f, 0.0f);
    sun.intensity = 11.0f;
    sun.bakeMode = BakeMode::Baked;
    work.texels = {texelAt({-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
                   texelAt({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
    const std::vector<TexelLight> lights = lightOf(*device, model.asset, work);
    CHECK(lights[0].direct.x == doctest::Approx(11.0f));
    CHECK(lights[1].direct.x == 0.0f);
    CHECK((lights[0].indirect == Vec3(0.0f))); // not that of the glass either
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a texel inside something is told from one that somebody can see")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // Seen from outside, the walls of a room show their back. Mirrored and turned it is still so.
    Model room({colored(Vec3(0.5f), Vec3(1.0f))});
    addRoom(room.mesh(), Vec3(20.0f, 20.0f, 1.0f), 0);
    Work work;
    work.texels = {texelAt({0.0f, 0.0f, 1.01f}, {0.0f, 0.0f, -1.0f}), // outside, against a wall
                   texelAt({0.0f, 0.0f, 0.99f}, {0.0f, 0.0f, -1.0f})};
    work.samples = 64;
    work.settings.bounces = 1;
    work.settings.gap = 0.0f; // the first is a centimeter away from the wall
    for (const f32 mirror : {1.0f, -1.0f})
    {
        CAPTURE(mirror);
        work.world = glm::scale(Mat4(1.0f), Vec3(mirror, 1.0f, 1.0f));
        const std::vector<TexelLight> lights = lightOf(*device, room.asset, work);
        CHECK(lights[0].insideFraction == 1.0f);
        CHECK((lights[0].indirect == Vec3(0.0f)));
        CHECK(lights[1].insideFraction == 0.0f);
        CHECK(lights[1].indirect.x == doctest::Approx(kPi));
    }
    // With two sides the walls are surfaces for who is outside too, unless they are those of a solid.
    room.asset.materials[0].doubleSided = true;
    const std::vector<TexelLight> lights = lightOf(*device, room.asset, work);
    CHECK(lights[0].insideFraction == 0.0f);
    CHECK(lights[0].indirect.x == doctest::Approx(kPi));
    for (MeshPart& part : room.mesh().parts)
    {
        part.closed = true;
    }
    CHECK(lightOf(*device, room.asset, work)[0].insideFraction == 1.0f);
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: nobody can look at a texel in a gap")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A floor, and a board a meter wide over it, which looks at it and shines.
    Model board({colored(Vec3(0.5f), Vec3(1.0f))});
    addQuad(board.mesh(), {-0.5f, 0.0f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0);
    Work work;
    work.samples = 256;
    work.settings.bounces = 1;
    work.texels = {texelAt({0.0f, -0.005f, 0.0f}, {0.0f, 1.0f, 0.0f}),    // half a centimeter under it
                   texelAt({0.0f, -0.05f, 0.0f}, {0.0f, 1.0f, 0.0f}),     // five
                   texelAt({0.505f, -0.005f, 0.0f}, {0.0f, 1.0f, 0.0f})}; // just out of its edge
    const std::vector<TexelLight> lights = lightOf(*device, board.asset, work);
    // All the directions but those that go more than 2 cm to the side: cos² of the angle where 5 mm up are
    // 20 along the way.
    CHECK(lights[0].insideFraction == doctest::Approx(1.0 - 1.0 / 16.0).epsilon(0.05));
    CHECK(lights[1].insideFraction == 0.0f);
    CHECK(lights[2].insideFraction < 0.5f);
    // It is only said: the light is there.
    CHECK(lights[0].indirect.x == doctest::Approx(kPi).epsilon(0.01));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: with the denoiser a few samples are as good as many")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A room with colored walls, a lamp in a corner and a shelf that throws a shadow: the whole floor.
    Model room({colored(Vec3(0.7f)), colored(Vec3(0.8f, 0.2f, 0.1f))});
    addRoom(room.mesh(), Vec3(2.0f, 1.25f, 2.0f), 0);
    addQuad(room.mesh(), {-1.0f, -0.4f, 0.5f}, {1.6f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 1);
    addQuad(room.mesh(), {-1.0f, -0.4f, -0.5f}, {1.6f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1);
    constexpr u16 kSide = 64;
    Work work;
    RenderLight& lamp = work.lights.emplace_back();
    lamp.position = Vec3(1.5f, 0.8f, -1.5f);
    lamp.intensity = 200.0f;
    for (u16 y = 0; y < kSide; ++y)
    {
        for (u16 x = 0; x < kSide; ++x)
        {
            const Vec3 position(-2.0f + 4.0f * (x + 0.5f) / kSide, -1.25f, -2.0f + 4.0f * (y + 0.5f) / kSide);
            work.texels.push_back(texelAt(position, {0.0f, 1.0f, 0.0f}, x, y));
        }
    }
    work.samples = 16;
    const std::vector<TexelLight> few = lightOf(*device, room.asset, work);
    work.samples = 1024;
    work.settings.seed = 2;
    const std::vector<TexelLight> many = lightOf(*device, room.asset, work);

    const kay::bake::LightmapSize size{kSide, kSide};
    const LightmapImage noisy = kay::bake::buildLightmapImage(size, work.texels, few);
    const LightmapImage reference = kay::bake::buildLightmapImage(size, work.texels, many);
    LightmapImage denoised = noisy;
    std::optional<kay::bake::Denoiser> denoiser = kay::bake::Denoiser::create();
    REQUIRE(denoiser.has_value());
    REQUIRE(denoiser->denoise(denoised));
    const auto errorOf = [&](const LightmapImage& image)
    {
        f64 sum = 0.0;
        for (usize i = 0; i < image.light.size(); ++i)
        {
            sum += f64{glm::length(image.light[i] - reference.light[i]) / glm::length(reference.light[i])};
        }
        return sum / static_cast<f64>(image.light.size());
    };
    MESSAGE("16 samples are " << errorOf(noisy) << " away from 1024, and " << errorOf(denoised)
                              << " without their noise");
    // The reference has a noise of its own: an eighth of that of 16 samples.
    CHECK(errorOf(denoised) < 0.08);
    CHECK(errorOf(denoised) < 0.2 * errorOf(noisy));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a probe in a uniform closed box has the light of the furnace on every side")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    const Vec3 albedo(0.5f, 0.8f, 0.0f);
    const Vec3 emitted(1.0f, 0.25f, 3.0f);
    Model box({colored(albedo, emitted)});
    const Vec3 half(2.0f, 1.5f, 3.0f);
    addRoom(box.mesh(), half, 0);
    Work work;
    work.probes = {{{0.3f, -1.0f, 0.2f}, 2.0f}, {{-1.5f, 0.9f, 2.1f}, 10.0f}};
    work.settings.bounces = 5;
    work.settings.sureBounces = 5;
    work.samples = 512;
    const std::vector<ProbeLight> probes = probesOf(*device, box.asset, work);
    for (usize i = 0; i < probes.size(); ++i)
    {
        CAPTURE(i);
        const ProbeLight& probe = probes[i];
        for (const Vec3& side : kSides)
        {
            const Vec3 illuminance = kay::math::valueAt(probe.indirect, side);
            for (int c = 0; c < 3; ++c)
            {
                CAPTURE(c);
                const f32 expected =
                    kPi * emitted[c] * (1.0f - std::pow(albedo[c], 5.0f)) / (1.0f - albedo[c]);
                CHECK(illuminance[c] == doctest::Approx(expected).epsilon(0.01));
            }
        }
        CHECK(probe.insideFraction == 0.0f);
        // How far the walls are, along the longest axis of each direction.
        for (int z = -1; z <= 1; ++z)
        {
            for (int y = -1; y <= 1; ++y)
            {
                for (int x = -1; x <= 1; ++x)
                {
                    const Vec3 way(static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(z));
                    f32 distance = work.probes[i].range;
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        if (way[axis] != 0.0f)
                        {
                            distance =
                                std::min(distance, half[axis] - way[axis] * work.probes[i].position[axis]);
                        }
                    }
                    CAPTURE(x);
                    CAPTURE(y);
                    CAPTURE(z);
                    const u8 stored = probe.distances[kay::assets::probeDirection(x, y, z)];
                    CHECK(std::abs(static_cast<f32>(stored) * work.probes[i].range / 255.0f - distance) <
                          work.probes[i].range / 255.0f);
                }
            }
        }
    }
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a probe has the light of the lamps that are baked and not that of the others")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A black room, so that there is only what comes straight from the lamp, with a screen under the lamp.
    Model room({colored(Vec3(0.0f))});
    addRoom(room.mesh(), Vec3(3.0f), 0);
    addQuad(room.mesh(), {1.0f, 0.0f, -0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 0);
    room.asset.materials[0].doubleSided = true;
    Work work;
    RenderLight& lamp = work.lights.emplace_back();
    lamp.position = Vec3(0.0f, 2.0f, 0.0f);
    lamp.intensity = 100.0f;
    lamp.bakeMode = BakeMode::Baked;
    // Under the lamp, and behind the screen.
    work.probes = {{{0.0f, 0.0f, 0.0f}, 1.0f}, {{2.0f, -1.0f, 0.0f}, 1.0f}};
    work.samples = 4;
    const std::vector<ProbeLight> baked = probesOf(*device, room.asset, work);
    // 100 cd from 2 m are 25 lux, which the harmonics make a little more on the side of the lamp.
    CHECK(kay::math::valueAt(baked[0].direct, {0.0f, 1.0f, 0.0f}).x ==
          doctest::Approx(25.0f * 1.0625f).epsilon(1e-3));
    CHECK(std::abs(kay::math::valueAt(baked[0].direct, {0.0f, -1.0f, 0.0f}).x) < 25.0f * 0.07f);
    CHECK((baked[1].direct == kay::math::SphericalHarmonics{}));
    lamp.bakeMode = BakeMode::Mixed;
    const std::vector<ProbeLight> mixed = probesOf(*device, room.asset, work);
    CHECK((mixed[0].direct == kay::math::SphericalHarmonics{}));
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: the sky gives a probe in the open the same light on every side")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    Model far({colored(Vec3(0.5f))});
    addQuad(far.mesh(), {500.0f, 0.0f, 0.0f}, {0.1f, 0.0f, 0.0f}, {0.0f, 0.1f, 0.0f}, 0);
    Work work;
    work.probes = {{{0.0f, 0.0f, 0.0f}, 1.0f}};
    work.settings.sky = Vec3(10.0f, 20.0f, 40.0f);
    work.samples = 1024;
    const ProbeLight probe = probesOf(*device, far.asset, work)[0];
    for (const Vec3& side : kSides)
    {
        const Vec3 illuminance = kay::math::valueAt(probe.indirect, side);
        for (int c = 0; c < 3; ++c)
        {
            CHECK(illuminance[c] == doctest::Approx(kPi * work.settings.sky[c]).epsilon(0.005));
        }
    }
    CHECK(probe.insideFraction == 0.0f);
    CHECK(probe.distances[kay::assets::probeDirection(1, 0, 0)] == 255);
    checkNoMessages(*device);
}

TEST_CASE("bake::PathTracer: a probe inside something knows it")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A room seen from the outside is a solid box: its surfaces look inward, so the box is turned inside out.
    Model box({colored(Vec3(0.5f))});
    addRoom(box.mesh(), Vec3(1.0f), 0);
    for (usize i = 0; i < box.mesh().indices.size(); i += 3)
    {
        std::swap(box.mesh().indices[i], box.mesh().indices[i + 1]);
    }
    for (MeshPart& part : box.mesh().parts)
    {
        part.closed = true;
    }
    Work work;
    work.probes = {{{0.0f, 0.0f, 0.0f}, 1.0f}, {{0.9f, -0.9f, 0.9f}, 1.0f}, {{1.1f, 0.0f, 0.0f}, 1.0f}};
    work.settings.sky = Vec3(1.0f);
    work.samples = 64;
    const std::vector<ProbeLight> probes = probesOf(*device, box.asset, work);
    CHECK(probes[0].insideFraction == 1.0f);
    CHECK(probes[1].insideFraction == 1.0f);
    CHECK(probes[2].insideFraction == 0.0f);
    checkNoMessages(*device);
}

TEST_CASE(
    "bake::PathTracer: the light of a probe does not depend on how the work is split and its noise is low")
{
    std::optional<kay::rhi::Device> device = createRayDevice();
    if (!device)
    {
        return;
    }
    // A room with a lamp panel in its ceiling: what a probe sees of it, and what the walls send back.
    Model room({colored(Vec3(0.7f)), colored(Vec3(0.0f), Vec3(100.0f))});
    addRoom(room.mesh(), Vec3(2.0f, 1.5f, 2.0f), 0);
    addQuad(room.mesh(), {-0.3f, 1.49f, -0.3f}, {0.6f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.6f}, 1);
    Work work;
    work.probes.assign(256, ProbePoint{{0.5f, 0.2f, -0.3f}, 1.0f}); // the same place, other samples
    work.samples = 2048;                                            // those of a level with 256
    const std::vector<ProbeLight> probes = probesOf(*device, room.asset, work);
    work.raysPerDispatch = 100000;
    const std::vector<ProbeLight> split = probesOf(*device, room.asset, work);
    usize different = 0;
    for (usize i = 0; i < probes.size(); ++i)
    {
        different += probes[i].indirect == split[i].indirect ? 0u : 1u;
    }
    CHECK(different == 0);
    f64 brightest = 0.0;
    f64 noisiest = 0.0;
    for (const Vec3& side : kSides)
    {
        f64 sum = 0.0;
        f64 squares = 0.0;
        for (const ProbeLight& probe : probes)
        {
            const f64 light = f64{kay::math::valueAt(probe.indirect, side).x};
            sum += light;
            squares += light * light;
        }
        const auto count = static_cast<f64>(probes.size());
        const f64 average = sum / count;
        brightest = std::max(brightest, average);
        noisiest = std::max(noisiest, std::sqrt(std::max(squares / count - average * average, 0.0)));
    }
    MESSAGE("noise of a probe: " << noisiest << " lx of " << brightest);
    CHECK(noisiest < 0.09 * brightest);
    checkNoMessages(*device);
}

TEST_CASE("bake: the light meets what never moves, also where there is no lightmap")
{
    kay::scene::Level level;
    SceneAsset asset;
    const auto add = [&](u32 parent, f32 mass, f32 density, bool hasMesh, bool hasLight)
    {
        kay::scene::LevelNode& node = level.nodes.emplace_back();
        node.id = static_cast<u32>(level.nodes.size());
        node.parent = parent;
        node.mass = mass;
        node.lightmapDensity = density;
        kay::assets::Node& placed = asset.nodes.emplace_back();
        const Mat4 world = glm::translate(Mat4(1.0f), Vec3(static_cast<f32>(node.id), 0.0f, 0.0f));
        std::copy_n(&world[0][0], 16, placed.worldTransform.begin());
        if (hasMesh)
        {
            node.mesh = kay::derivedGuid({}, "test", "mesh");
            placed.mesh = 0;
        }
        if (hasLight)
        {
            placed.light = static_cast<u32>(asset.lights.size());
            asset.lights.emplace_back().intensity = static_cast<f32>(node.id);
        }
    };
    asset.meshes.emplace_back();
    add(0, 0.0f, 1.0f, true, false); // 1: a wall
    add(0, 5.0f, 1.0f, true, false); // 2: a chair
    add(2, 0.0f, 1.0f, true, true);  // 3: a lamp on the chair
    add(0, 0.0f, 0.0f, true, false); // 4: without a lightmap
    add(0, 0.0f, 1.0f, false, true); // 5: a lamp
    add(0, 0.0f, 1.0f, false, true); // 6: another, all in the lightmaps
    add(0, 0.0f, 1.0f, false, true); // 7: a torch, of which they have nothing
    level.nodes[3].bakeEmission = false;
    asset.lights[asset.nodes[5].light].bakeMode = BakeMode::Baked;
    asset.lights[asset.nodes[6].light].bakeMode = BakeMode::Realtime;
    const StillScene scene = kay::bake::stillScene(level, asset, 10);
    REQUIRE(scene.instances.size() == 2);
    CHECK(scene.instances[0].mesh == 10);
    CHECK(scene.instances[0].world[3].x == 1.0f);
    CHECK(scene.instances[0].emits);
    CHECK(scene.instances[1].world[3].x == 4.0f);
    CHECK_FALSE(scene.instances[1].emits);
    REQUIRE(scene.lights.size() == 2);
    CHECK(scene.lights[0].position.x == 5.0f);
    CHECK(scene.lights[0].intensity == 5.0f);
    CHECK((scene.lights[0].bakeMode == BakeMode::Mixed));
    CHECK(scene.lights[1].intensity == 6.0f);
    CHECK((scene.lights[1].bakeMode == BakeMode::Baked));
}
