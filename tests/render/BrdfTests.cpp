// SPDX-License-Identifier: MIT
// The BRDF of shaders/common/brdf.slang. On the GPU, tests/shaders/brdf_test.slang runs its functions on a
// table of cases (directions, roughness, metallic, colors, distances, cones) and the results must match the
// C++ reference of BrdfReference.h within 1e-4, relative. On the CPU only, the reference itself: the energy
// each lobe reflects, the symmetry between light and view, Fresnel at normal incidence, the white furnace of
// the ambient light and the limits of its occlusion.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "BrdfReference.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/DfgTable.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

#ifndef KAY_TEST_SHADER_DIR
#    error "KAY_TEST_SHADER_DIR must name the compiled test shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::math::Vec2;
using kay::math::Vec3;
using kay::rhi::Device;
using kay::tests::brdf::DVec3;
namespace brdf = kay::tests::brdf;

// Mirror of BrdfCase in tests/shaders/brdf_test.slang: 88 bytes, scalar layout.
struct BrdfCase
{
    Vec3 normal{0.0f};
    Vec3 toLight{0.0f};
    Vec3 toCamera{0.0f};
    Vec3 baseColor{0.0f};
    f32 metallic = 0.0f;
    f32 roughness = 0.0f;
    f32 distanceSquared = 0.0f;
    f32 invRangeSquared = 0.0f;
    f32 cosAngle = 0.0f;
    f32 spotScale = 0.0f;
    f32 spotOffset = 1.0f;
    f32 occlusion = 1.0f;
    Vec2 dfg{0.0f};
};
static_assert(sizeof(BrdfCase) == 88 && offsetof(BrdfCase, metallic) == 48 &&
              offsetof(BrdfCase, occlusion) == 76 && offsetof(BrdfCase, dfg) == 80);

// Mirror of BrdfResult in tests/shaders/brdf_test.slang: 92 bytes.
struct BrdfResult
{
    Vec3 brdf{0.0f};
    Vec3 ambient{0.0f};
    Vec3 fresnel{0.0f};
    f32 distribution = 0.0f;
    f32 visibility = 0.0f;
    f32 distance = 0.0f;
    f32 spot = 0.0f;
    Vec3 bounces{0.0f};
    Vec3 occluded{0.0f};
    Vec3 bounced{0.0f};
    f32 specular = 0.0f;
};
static_assert(sizeof(BrdfResult) == 92 && offsetof(BrdfResult, distribution) == 36 &&
              offsetof(BrdfResult, bounces) == 52 && offsetof(BrdfResult, specular) == 88);

// Mirror of the push constants of brdf_test.slang.
struct BrdfTestConstants
{
    u64 cases = 0;   // Device::bufferAddress of the BrdfCase array
    u64 results = 0; // of the BrdfResult array, as long
    u32 count = 0;
    u32 padding = 0;
};

// What the cases of the table are made of. The cones are those of spot lights, as angles from the axis in
// radians: KHR_lights_punctual's default, a narrow one and one with a soft edge.
struct TableMaterial
{
    Vec3 baseColor;
    f32 metallic;
};
const std::array<TableMaterial, 4> kMaterials = {{
    {Vec3(0.9f, 0.5f, 0.2f), 0.0f},
    {Vec3(0.9f, 0.5f, 0.2f), 0.5f},
    {Vec3(0.9f, 0.5f, 0.2f), 1.0f},
    {Vec3(1.0f), 0.0f}, // white: the furnace of the ambient light
}};
constexpr std::array<f32, 4> kRoughness = {0.0f, 0.3f, 0.7f, 1.0f};      // 0 becomes the minimum, 0.045
constexpr std::array<f32, 4> kPolarAngles = {0.0f, 30.0f, 60.0f, 85.0f}; // degrees from the normal
constexpr std::array<f32, 3> kAzimuths = {0.0f, 90.0f, 180.0f};          // of the light from the view
constexpr std::array<f32, 6> kDistances = {0.005f, 0.5f, 1.0f, 2.5f, 4.9f, 6.0f}; // meters
constexpr std::array<f32, 2> kRanges = {0.0f, 5.0f};                              // 0: none
constexpr std::array<std::array<f32, 2>, 3> kCones = {{{0.0f, 0.785398f}, {0.2f, 0.5f}, {0.35f, 0.45f}}};
constexpr std::array<f32, 6> kSpotAngles = {0.0f, 0.1f, 0.25f, 0.4f, 0.6f, 1.0f};
// Seven, so that each one meets every direction, roughness and material over the table.
constexpr std::array<f32, 7> kOcclusions = {0.0f, 0.1f, 0.3f, 0.5f, 0.7f, 0.9f, 1.0f};

// A unit vector `polar` degrees from `normal`, turned `azimuth` degrees around it.
[[nodiscard]] Vec3 direction(const Vec3& normal, f32 polar, f32 azimuth)
{
    const Vec3 helper = std::abs(normal.z) < 0.9f ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(1.0f, 0.0f, 0.0f);
    const DVec3 n(normal);
    const DVec3 t = glm::normalize(glm::cross(DVec3(helper), n));
    const DVec3 b = glm::cross(n, t);
    const double theta = static_cast<double>(polar) * kay::tests::brdf::kPi / 180.0;
    const double phi = static_cast<double>(azimuth) * kay::tests::brdf::kPi / 180.0;
    return Vec3(std::sin(theta) * (std::cos(phi) * t + std::sin(phi) * b) + std::cos(theta) * n);
}

// Every combination of the lists above, with the distances and the cones taken in turn.
[[nodiscard]] std::vector<BrdfCase> makeCases()
{
    const std::array<Vec3, 2> normals = {Vec3(0.0f, 0.0f, 1.0f), glm::normalize(Vec3(0.3f, -0.5f, 0.8f))};
    std::vector<BrdfCase> cases;
    for (const Vec3& normal : normals)
    {
        for (const TableMaterial& material : kMaterials)
        {
            for (const f32 roughness : kRoughness)
            {
                for (const f32 lightAngle : kPolarAngles)
                {
                    for (const f32 viewAngle : kPolarAngles)
                    {
                        for (const f32 azimuth : kAzimuths)
                        {
                            const usize i = cases.size();
                            BrdfCase c;
                            c.normal = normal;
                            c.toLight = direction(normal, lightAngle, azimuth);
                            c.toCamera = direction(normal, viewAngle, 0.0f);
                            c.baseColor = material.baseColor;
                            c.metallic = material.metallic;
                            c.roughness = roughness;
                            const f32 distance = kDistances[i % kDistances.size()];
                            const f32 range = kRanges[(i / kDistances.size()) % kRanges.size()];
                            c.distanceSquared = distance * distance;
                            c.invRangeSquared = range > 0.0f ? 1.0f / (range * range) : 0.0f;
                            // The factors of the cones as the engine computes them (LightingPass).
                            const std::array<f32, 2>& cone = kCones[i % kCones.size()];
                            const f32 cosOuter = std::cos(cone[1]);
                            c.spotScale = 1.0f / std::max(std::cos(cone[0]) - cosOuter, 0.001f);
                            c.spotOffset = -cosOuter * c.spotScale;
                            c.cosAngle = std::cos(kSpotAngles[i % kSpotAngles.size()]);
                            c.occlusion = kOcclusions[i % kOcclusions.size()];
                            c.dfg = kay::render::dfgAt(glm::max(glm::dot(c.normal, c.toCamera), 1e-4f),
                                                       std::max(roughness, 0.045f));
                            cases.push_back(c);
                        }
                    }
                }
            }
        }
    }
    return cases;
}

// Within 1e-4 of the reference, relative; values near zero within 1e-7.
[[nodiscard]] bool close(double gpu, double reference)
{
    return std::abs(gpu - reference) <= 1e-4 * std::abs(reference) + 1e-7;
}

[[nodiscard]] bool close(f32 gpu, double reference)
{
    return close(static_cast<double>(gpu), reference);
}

[[nodiscard]] bool close(const Vec3& gpu, const DVec3& reference)
{
    return close(gpu.x, reference.x) && close(gpu.y, reference.y) && close(gpu.z, reference.z);
}

// The same for values between 0 and 1 that come from the difference of two others of that size, such as the
// occlusions: within 1e-5.
[[nodiscard]] bool closeFraction(double gpu, double reference)
{
    return std::abs(gpu - reference) <= 1e-5;
}

[[nodiscard]] bool closeFraction(const Vec3& gpu, const DVec3& reference)
{
    return closeFraction(static_cast<double>(gpu.x), reference.x) &&
           closeFraction(static_cast<double>(gpu.y), reference.y) &&
           closeFraction(static_cast<double>(gpu.z), reference.z);
}

[[nodiscard]] double toDouble(f32 value)
{
    return static_cast<double>(value);
}

// The view direction θ from the normal +Z, in the XZ plane.
[[nodiscard]] DVec3 viewAt(double theta)
{
    return DVec3(std::sin(theta), 0.0, std::cos(theta));
}

constexpr u32 kSamplesPerSide = 128;

// The directional albedo of the specular lobe for the view v over the normal +Z: the integral over the
// hemisphere of lobe(l, v) × n·l, red channel, by importance sampling of the GGX distribution on a
// stratified grid. Each sample's weight is lobe × n·l / pdf, with pdf = D(h) (n·h) / (4 v·h).
[[nodiscard]] double specularAlbedo(const brdf::Material& material, const DVec3& v)
{
    const DVec3 n(0.0, 0.0, 1.0);
    const double a2 = material.alpha * material.alpha;
    double sum = 0.0;
    for (u32 i = 0; i < kSamplesPerSide; ++i)
    {
        for (u32 j = 0; j < kSamplesPerSide; ++j)
        {
            const double u1 = (i + 0.5) / kSamplesPerSide;
            const double u2 = (j + 0.5) / kSamplesPerSide;
            const double cosH = std::sqrt((1.0 - u1) / (1.0 + (a2 - 1.0) * u1));
            const double sinH = std::sqrt(std::max(0.0, 1.0 - cosH * cosH));
            const double phi = 2.0 * brdf::kPi * u2;
            const DVec3 h(sinH * std::cos(phi), sinH * std::sin(phi), cosH);
            const double vDotH = glm::dot(v, h);
            const DVec3 l = 2.0 * vDotH * h - v;
            if (vDotH <= 0.0 || l.z <= 0.0)
            {
                continue;
            }
            const double pdf = brdf::distribution(cosH, material.alpha) * cosH / (4.0 * vDotH);
            sum += brdf::specularLobe(material, n, l, v).x * l.z / pdf;
        }
    }
    return sum / (kSamplesPerSide * kSamplesPerSide);
}

// The same for the diffuse lobe, with cosine-weighted samples: the weight is lobe × π.
[[nodiscard]] double diffuseAlbedo(const brdf::Material& material, const DVec3& v)
{
    const DVec3 n(0.0, 0.0, 1.0);
    double sum = 0.0;
    for (u32 i = 0; i < kSamplesPerSide; ++i)
    {
        for (u32 j = 0; j < kSamplesPerSide; ++j)
        {
            const double u1 = (i + 0.5) / kSamplesPerSide;
            const double phi = 2.0 * brdf::kPi * (j + 0.5) / kSamplesPerSide;
            const double sinL = std::sqrt(u1);
            const DVec3 l(sinL * std::cos(phi), sinL * std::sin(phi), std::sqrt(1.0 - u1));
            sum += brdf::diffuseLobe(material, n, l, v).x * brdf::kPi;
        }
    }
    return sum / (kSamplesPerSide * kSamplesPerSide);
}

constexpr std::array<double, 6> kAlbedoRoughness = {0.0, 0.1, 0.25, 0.5, 0.75, 1.0};
constexpr std::array<double, 5> kAlbedoViewAngles = {0.0, 30.0, 60.0, 80.0, 89.0}; // degrees

} // namespace

TEST_CASE("render::common/brdf: each lobe reflects at most the light it receives")
{
    // A white metal is the specular lobe alone, with F = 1; a white dielectric has both lobes. Each lobe
    // keeps its directional albedo within 1 at every roughness and view angle (plus the error of the
    // integration, below 1e-3). Their sum, glTF's BRDF, does not: for a white dielectric it reaches about
    // 1.14 at grazing angles, because the diffuse lobe is weighted by 1 − F(v·h) of each light direction
    // and not by the light the specular lobe reflects on the whole. The model of the specification accepts
    // that, and the light of the other bounces (multipleBounceScale) does not change it.
    for (const double roughness : kAlbedoRoughness)
    {
        for (const double degrees : kAlbedoViewAngles)
        {
            CAPTURE(roughness);
            CAPTURE(degrees);
            const DVec3 v = viewAt(degrees * brdf::kPi / 180.0);
            const brdf::Material metal = brdf::material(DVec3(1.0), 1.0, roughness);
            const brdf::Material dielectric = brdf::material(DVec3(1.0), 0.0, roughness);
            const double metalAlbedo = specularAlbedo(metal, v);
            CHECK(metalAlbedo > 0.0);
            CHECK(metalAlbedo <= 1.001);
            CHECK(specularAlbedo(dielectric, v) <= 1.001);
            CHECK(diffuseAlbedo(dielectric, v) <= 1.001);
            CHECK(diffuseAlbedo(metal, v) == 0.0);
        }
    }
    // A white metal at roughness 1 seen from above has an albedo known in closed form: D = 1/π and
    // V = 1 / (2 (n·l + 1)) make the integral 1 − ln 2. It checks the normalization of D and V.
    const double roughAlbedo = specularAlbedo(brdf::material(DVec3(1.0), 1.0, 1.0), viewAt(0.0));
    CHECK(roughAlbedo == doctest::Approx(1.0 - std::log(2.0)).epsilon(2e-3));
}

TEST_CASE("render::common/brdf: swapping light and view does not change the BRDF")
{
    const DVec3 n = glm::normalize(DVec3(0.3, -0.5, 0.8));
    for (const TableMaterial& table : kMaterials)
    {
        for (const f32 roughness : kRoughness)
        {
            const brdf::Material material =
                brdf::material(DVec3(table.baseColor), toDouble(table.metallic), toDouble(roughness));
            for (const f32 lightAngle : kPolarAngles)
            {
                for (const f32 viewAngle : kPolarAngles)
                {
                    for (const f32 azimuth : kAzimuths)
                    {
                        // Of unit length in double precision: rounded to float, l·h and v·h would differ.
                        const DVec3 l = glm::normalize(DVec3(direction(Vec3(n), lightAngle, azimuth)));
                        const DVec3 v = glm::normalize(DVec3(direction(Vec3(n), viewAngle, 0.0f)));
                        const DVec3 forward = brdf::evaluateOneBounce(material, n, l, v);
                        const DVec3 backward = brdf::evaluateOneBounce(material, n, v, l);
                        for (glm::length_t channel = 0; channel < 3; ++channel)
                        {
                            CHECK(forward[channel] == doctest::Approx(backward[channel]).epsilon(1e-12));
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("render::common/brdf: Fresnel is f0 at normal incidence and the white furnace returns its light")
{
    for (const double f0 : {0.0, 0.04, 0.5, 1.0})
    {
        CHECK(brdf::fresnel(DVec3(f0), 1.0).x == f0);
        CHECK(brdf::fresnel(DVec3(f0), 0.0).x == doctest::Approx(1.0));
    }
    // A white dielectric under a white environment of luminance 2 sends back 2 in every direction, at every
    // roughness: what the specular part reflects the diffuse part lacks.
    for (const double roughness : kAlbedoRoughness)
    {
        for (const double degrees : kAlbedoViewAngles)
        {
            const brdf::Material white = brdf::material(DVec3(1.0), 0.0, roughness);
            const DVec3 v = viewAt(degrees * brdf::kPi / 180.0);
            CHECK(brdf::ambientRadiance(white, DVec3(0.0, 0.0, 1.0), v, 2.0).x == doctest::Approx(2.0));
            // With all the bounces a white metal sends it all back too.
            const brdf::Material metal = brdf::material(DVec3(1.0), 1.0, roughness);
            CHECK(brdf::ambientRadiance(metal, DVec3(0.0, 0.0, 1.0), v, 2.0).x == doctest::Approx(2.0));
        }
    }
}

TEST_CASE("render::common/brdf: the bounces only add light and no occlusion leaves the ambient light whole")
{
    for (const double color : {0.0, 0.04, 0.18, 0.5, 0.8, 1.0})
    {
        CAPTURE(color);
        double previous = 0.0;
        for (u32 step = 0; step <= 100; ++step)
        {
            const double occlusion = step / 100.0;
            CAPTURE(occlusion);
            const double bounced = brdf::multiBounceOcclusion(occlusion, DVec3(color)).x;
            // Never below the occlusion it starts from, never above 1, and more light with less occlusion.
            CHECK(bounced >= occlusion);
            CHECK(bounced <= 1.0);
            CHECK(bounced >= previous);
            previous = bounced;
        }
        CHECK(brdf::multiBounceOcclusion(0.0, DVec3(color)).x == 0.0);
        CHECK(std::abs(brdf::multiBounceOcclusion(1.0, DVec3(color)).x - 1.0) <= 1e-3);
    }
    // The lighter the surface, the more light comes back.
    const DVec3 bounced = brdf::multiBounceOcclusion(0.5, DVec3(0.1, 0.5, 0.9));
    CHECK(bounced.x < bounced.y);
    CHECK(bounced.y < bounced.z);

    for (const double roughness : kAlbedoRoughness)
    {
        for (const double degrees : kAlbedoViewAngles)
        {
            const double nDotV = std::cos(degrees * brdf::kPi / 180.0);
            const double alpha = brdf::material(DVec3(1.0), 0.0, roughness).alpha;
            CHECK(brdf::specularOcclusion(1.0, nDotV, alpha) == 1.0);
            CHECK(brdf::specularOcclusion(0.0, nDotV, alpha) == 0.0);
        }
    }
}

TEST_CASE("render::common/brdf: the GPU computes what the reference does")
{
    const std::vector<BrdfCase> cases = makeCases();
    std::optional<Device> device = []
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        return Device::create(desc);
    }();
    REQUIRE(device.has_value());
    const std::optional<std::vector<std::byte>> shader =
        kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "brdf_test.spv");
    REQUIRE(shader.has_value());
    kay::rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = *shader;
    pipelineDesc.debugName = "test: BRDF";
    const kay::rhi::PipelineHandle pipeline = device->createComputePipeline(pipelineDesc);
    REQUIRE(pipeline.isValid());
    kay::rhi::BufferDesc casesDesc;
    casesDesc.size = cases.size() * sizeof(BrdfCase);
    casesDesc.memory = kay::rhi::MemoryType::Upload;
    casesDesc.debugName = "test: BRDF cases";
    const kay::rhi::BufferHandle casesBuffer = device->createBuffer(casesDesc);
    kay::rhi::BufferDesc resultsDesc;
    resultsDesc.size = cases.size() * sizeof(BrdfResult);
    resultsDesc.debugName = "test: BRDF results";
    const kay::rhi::BufferHandle resultsBuffer = device->createBuffer(resultsDesc);
    REQUIRE(casesBuffer.isValid());
    REQUIRE(resultsBuffer.isValid());
    std::memcpy(device->mappedMemory(casesBuffer).data(), cases.data(), cases.size() * sizeof(BrdfCase));

    BrdfTestConstants constants;
    constants.cases = device->bufferAddress(casesBuffer);
    constants.results = device->bufferAddress(resultsBuffer);
    constants.count = static_cast<u32>(cases.size());
    REQUIRE(device->submitImmediate(
        [&](kay::rhi::CommandList& commands)
        {
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch((constants.count + 63) / 64);
        }));
    std::vector<BrdfResult> results(cases.size());
    REQUIRE(device->readBuffer(resultsBuffer, 0, std::as_writable_bytes(std::span<BrdfResult>(results))));

    u32 wrong = 0;
    u32 furnaceCases = 0;
    u32 normalIncidenceCases = 0;
    for (usize i = 0; i < cases.size(); ++i)
    {
        const BrdfCase& c = cases[i];
        const BrdfResult& gpu = results[i];
        // The reference takes the vectors of unit length in double precision. Rounded to float they are not
        // quite, and near the peak of a smooth surface 1 − (n·h)², which the reference computes from n·h,
        // would move D by several percent; the shader computes it as |n × h|², which does not depend on it.
        const DVec3 n = glm::normalize(DVec3(c.normal));
        const DVec3 l = glm::normalize(DVec3(c.toLight));
        const DVec3 v = glm::normalize(DVec3(c.toCamera));
        const brdf::Material material =
            brdf::material(DVec3(c.baseColor), toDouble(c.metallic), toDouble(c.roughness));
        const brdf::Angles angles = brdf::angles(n, l, v);
        const std::array<f32, 2>& cone = kCones[i % kCones.size()];
        const f32 range = kRanges[(i / kDistances.size()) % kRanges.size()];
        const DVec3 expectedBrdf = brdf::evaluate(material, n, l, v);
        const double expectedDistance =
            brdf::distanceAttenuation(toDouble(c.distanceSquared), toDouble(range));
        const double expectedSpot =
            brdf::spotAttenuation(toDouble(c.cosAngle), toDouble(cone[0]), toDouble(cone[1]));
        const double occlusion = toDouble(c.occlusion);
        const bool sameOcclusion =
            closeFraction(gpu.bounces, brdf::multiBounceOcclusion(occlusion, material.diffuseColor)) &&
            closeFraction(gpu.occluded, brdf::ambientRadiance(material, n, v, 1.0, occlusion)) &&
            closeFraction(gpu.bounced, brdf::ambientRadiance(material, n, v, 1.0, occlusion, true)) &&
            closeFraction(toDouble(gpu.specular),
                          brdf::specularOcclusion(occlusion, angles.nDotV, material.alpha));
        const bool same =
            sameOcclusion && close(gpu.brdf, expectedBrdf) &&
            close(gpu.ambient, brdf::ambientRadiance(material, n, v, 1.0)) &&
            close(gpu.fresnel, brdf::fresnel(material.f0, angles.vDotH)) &&
            close(gpu.distribution, brdf::distribution(angles.nDotH, material.alpha)) &&
            close(gpu.visibility, brdf::visibility(angles.nDotV, angles.nDotL, material.alpha)) &&
            close(gpu.distance, expectedDistance) && close(gpu.spot, expectedSpot);
        if (!same)
        {
            if (wrong == 0)
            {
                // The first case that differs.
                CAPTURE(i);
                CAPTURE(c.roughness);
                CAPTURE(c.metallic);
                CAPTURE(c.occlusion);
                CAPTURE(sameOcclusion);
                CAPTURE(gpu.brdf.x);
                CAPTURE(expectedBrdf.x);
                CAPTURE(gpu.distance);
                CAPTURE(expectedDistance);
                CAPTURE(gpu.spot);
                CAPTURE(expectedSpot);
                CHECK(same);
            }
            ++wrong;
        }
        // Fresnel at normal incidence (light and view along the normal) is f0.
        if (c.toLight == c.normal && c.toCamera == c.normal)
        {
            ++normalIncidenceCases;
            CHECK(close(gpu.fresnel, material.f0));
        }
        // The white furnace: a white surface sends back the ambient luminance, 1.
        if (c.baseColor == Vec3(1.0f) && c.metallic == 0.0f)
        {
            ++furnaceCases;
            CHECK(gpu.ambient.x == doctest::Approx(1.0f).epsilon(1e-5));
        }
    }
    CHECK(wrong == 0u);
    CHECK(normalIncidenceCases > 0u);
    CHECK(furnaceCases > 0u);

    device->destroyPipeline(pipeline);
    device->destroyBuffer(casesBuffer);
    device->destroyBuffer(resultsBuffer);
    CHECK(device->validationMessageCount() == 0u);
    CHECK(device->loaderMessageCount() == 0u);
}
