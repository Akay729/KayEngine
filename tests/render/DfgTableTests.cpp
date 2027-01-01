// SPDX-License-Identifier: MIT
// render::dfgAt against the integral it stands for, computed here over the directions of the light, while
// make_dfg_table.py goes through the normals of the microfacets.
#include <algorithm>
#include <array>
#include <cmath>

#include <doctest/doctest.h>

#include "BrdfReference.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/DfgTable.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::tests::brdf::DVec3;
namespace brdf = kay::tests::brdf;

// A and B: the integral over the hemisphere of D V n·l, with the two parts of Schlick's Fresnel. The light
// goes through a grid that is finer around the mirror direction, where the lobe is.
[[nodiscard]] glm::dvec2 integrate(double nDotV, double roughness)
{
    constexpr u32 kPolar = 600;
    constexpr u32 kAround = 240;
    const DVec3 normal(0.0, 0.0, 1.0);
    const DVec3 view(std::sqrt(1.0 - nDotV * nDotV), 0.0, nDotV);
    const DVec3 mirror(-view.x, 0.0, view.z);
    const DVec3 side(view.z, 0.0, view.x); // perpendicular to it, in the plane of the view
    const double alpha = roughness * roughness;
    glm::dvec2 sum(0.0);
    for (u32 i = 0; i < kPolar; ++i)
    {
        // From the mirror direction to the opposite one, in steps that grow with the fourth power.
        const double from = brdf::kPi * std::pow(static_cast<double>(i) / kPolar, 4.0);
        const double to = brdf::kPi * std::pow(static_cast<double>(i + 1) / kPolar, 4.0);
        const double angle = 0.5 * (from + to);
        const double solidAngle = 2.0 * brdf::kPi * (std::cos(from) - std::cos(to)) / kAround;
        for (u32 j = 0; j < kAround; ++j)
        {
            const double turn = 2.0 * brdf::kPi * (j + 0.5) / kAround;
            const DVec3 light =
                std::cos(angle) * mirror +
                std::sin(angle) * (std::cos(turn) * side + std::sin(turn) * DVec3(0.0, 1.0, 0.0));
            if (light.z <= 0.0)
            {
                continue;
            }
            const brdf::Angles angles = brdf::angles(normal, light, view);
            const double lobe = brdf::distribution(angles.nDotH, alpha) *
                                brdf::visibility(angles.nDotV, angles.nDotL, alpha) * light.z * solidAngle;
            const double fresnel = std::pow(1.0 - angles.vDotH, 5.0);
            sum += glm::dvec2(1.0 - fresnel, fresnel) * lobe;
        }
    }
    return sum;
}

} // namespace

TEST_CASE("render::dfgAt: the table is the integral of the specular lobe")
{
    for (const double roughness : {0.15, 0.33, 0.5, 0.71, 0.9, 1.0})
    {
        for (const double nDotV : {0.03, 0.1, 0.27, 0.5, 0.83, 1.0})
        {
            CAPTURE(roughness);
            CAPTURE(nDotV);
            const glm::dvec2 exact = integrate(nDotV, roughness);
            const glm::dvec2 entry(kay::render::dfgAt(static_cast<f32>(nDotV), static_cast<f32>(roughness)));
            CHECK(std::abs(entry.x - exact.x) < 0.01);
            CHECK(std::abs(entry.y - exact.y) < 0.01);
            // What a dielectric reflects, which is little, is more precise.
            CHECK(std::abs(0.04 * (entry.x - exact.x) + entry.y - exact.y) < 0.006);
        }
    }
    // A white metal at roughness 1 seen from above: 1 - ln 2, in closed form.
    const kay::math::Vec2 rough = kay::render::dfgAt(1.0f, 1.0f);
    CHECK(rough.x + rough.y == doctest::Approx(1.0 - std::log(2.0)).epsilon(0.005));
    // Beyond its edges it is the same as there.
    CHECK((kay::render::dfgAt(2.0f, 3.0f) == rough));
    CHECK((kay::render::dfgAt(-1.0f, 0.5f) == kay::render::dfgAt(0.0f, 0.5f)));
}
