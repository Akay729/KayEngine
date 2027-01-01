// SPDX-License-Identifier: MIT
// A C++ reference of shaders/common/brdf.slang and of the light of one render::RenderLight in
// shaders/lighting.slang, in double precision, written from the formulas of glTF 2.0 (Appendix B) and of
// KHR_lights_punctual: tests/render/BrdfTests.cpp and LightingTests.cpp compare what the GPU computes with
// it. The spot's falloff and the range come from the angles and the distance, as the extension defines them,
// not from the factors the engine derives (GpuLight).
#pragma once

#include <algorithm>
#include <cmath>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/DfgTable.h"
#include "kay/render/RenderView.h"

namespace kay::tests::brdf
{

using DVec3 = glm::dvec3;

inline constexpr double kPi = 3.14159265358979323846;
// The constants of common/brdf.slang.
inline constexpr double kMinPerceptualRoughness = 0.045;
inline constexpr double kDielectricF0 = 0.04;
inline constexpr double kMinNDotV = 1e-4;
inline constexpr double kMinDistanceSquared = 1e-4;

struct Material
{
    DVec3 diffuseColor{0.0};
    DVec3 f0{0.0};
    double perceptualRoughness = 1.0;
    double alpha = 1.0;
};

// The metallic-roughness parameters of glTF as the BRDF uses them.
[[nodiscard]] inline Material material(const DVec3& baseColor, double metallic, double perceptualRoughness)
{
    Material result;
    result.diffuseColor = baseColor * (1.0 - metallic);
    result.f0 = DVec3(kDielectricF0) * (1.0 - metallic) + baseColor * metallic;
    result.perceptualRoughness = std::clamp(perceptualRoughness, kMinPerceptualRoughness, 1.0);
    result.alpha = result.perceptualRoughness * result.perceptualRoughness;
    return result;
}

// F = f0 + (1 − f0) (1 − v·h)⁵
[[nodiscard]] inline DVec3 fresnel(const DVec3& f0, double vDotH)
{
    return f0 + (DVec3(1.0) - f0) * std::pow(1.0 - vDotH, 5.0);
}

// D = α² / (π ((n·h)² (α² − 1) + 1)²)
[[nodiscard]] inline double distribution(double nDotH, double alpha)
{
    const double a2 = alpha * alpha;
    const double d = nDotH * nDotH * (a2 - 1.0) + 1.0;
    return a2 / (kPi * d * d);
}

// V = 0.5 / (n·l √((n·v)² (1 − α²) + α²) + n·v √((n·l)² (1 − α²) + α²))
[[nodiscard]] inline double visibility(double nDotV, double nDotL, double alpha)
{
    const double a2 = alpha * alpha;
    const double ggxV = nDotL * std::sqrt(nDotV * nDotV * (1.0 - a2) + a2);
    const double ggxL = nDotV * std::sqrt(nDotL * nDotL * (1.0 - a2) + a2);
    return 0.5 / (ggxV + ggxL);
}

// The cosines a pair of directions gives, clamped as common/brdf.slang clamps them.
struct Angles
{
    double nDotL = 0.0;
    double nDotV = 0.0;
    double nDotH = 0.0;
    double vDotH = 0.0;
};

[[nodiscard]] inline Angles angles(const DVec3& n, const DVec3& l, const DVec3& v)
{
    const DVec3 h = glm::normalize(l + v);
    Angles result;
    result.nDotL = std::clamp(glm::dot(n, l), 0.0, 1.0);
    result.nDotV = std::max(glm::dot(n, v), kMinNDotV);
    result.nDotH = std::clamp(glm::dot(n, h), 0.0, 1.0);
    result.vDotH = std::clamp(glm::dot(v, h), 0.0, 1.0);
    return result;
}

// The two lobes of f(l, v), apart: the tests integrate each one on its own.
// (1 − F) × diffuseColor / π
[[nodiscard]] inline DVec3 diffuseLobe(const Material& material, const DVec3& n, const DVec3& l,
                                       const DVec3& v)
{
    const Angles a = angles(n, l, v);
    return (DVec3(1.0) - fresnel(material.f0, a.vDotH)) * material.diffuseColor / kPi;
}

// F × D × V
[[nodiscard]] inline DVec3 specularLobe(const Material& material, const DVec3& n, const DVec3& l,
                                        const DVec3& v)
{
    const Angles a = angles(n, l, v);
    return fresnel(material.f0, a.vDotH) * distribution(a.nDotH, material.alpha) *
           visibility(a.nDotV, a.nDotL, material.alpha);
}

// f(l, v), in 1/sr, as glTF has it: the light bounces once among the microfacets.
[[nodiscard]] inline DVec3 evaluateOneBounce(const Material& material, const DVec3& n, const DVec3& l,
                                             const DVec3& v)
{
    return diffuseLobe(material, n, l, v) + specularLobe(material, n, l, v);
}

// The entry of the table of render::DfgTable for a view: its values are up to DfgTableTests.cpp.
[[nodiscard]] inline glm::dvec2 dfg(const Material& material, double nDotV)
{
    return glm::dvec2(render::dfgAt(static_cast<f32>(nDotV), static_cast<f32>(material.perceptualRoughness)));
}

// What the light of the other bounces adds to the specular lobe: 1 + f0 (1 / E − 1), with E the part of the
// light that a white metal reflects at the first one.
[[nodiscard]] inline DVec3 multipleBounceScale(const DVec3& f0, const glm::dvec2& dfg)
{
    return DVec3(1.0) + f0 * (1.0 / (dfg.x + dfg.y) - 1.0);
}

// f(l, v) with all the bounces.
[[nodiscard]] inline DVec3 evaluate(const Material& material, const DVec3& n, const DVec3& l, const DVec3& v)
{
    return diffuseLobe(material, n, l, v) +
           specularLobe(material, n, l, v) *
               multipleBounceScale(material.f0, dfg(material, angles(n, l, v).nDotV));
}

// KHR_lights_punctual: max(min(1 − (d / range)⁴, 1), 0) / d², with range 0 for none.
[[nodiscard]] inline double distanceAttenuation(double distanceSquared, double range)
{
    double window = 1.0;
    if (range > 0.0)
    {
        const double ratio = std::sqrt(distanceSquared) / range;
        window = std::clamp(1.0 - std::pow(ratio, 4.0), 0.0, 1.0);
    }
    return window / std::max(distanceSquared, kMinDistanceSquared);
}

// KHR_lights_punctual: the smooth step between the cones of a spot light, squared.
[[nodiscard]] inline double spotAttenuation(double cosAngle, double innerConeAngle, double outerConeAngle)
{
    const double cosOuter = std::cos(outerConeAngle);
    const double scale = 1.0 / std::max(0.001, std::cos(innerConeAngle) - cosOuter);
    const double t = std::clamp((cosAngle - cosOuter) * scale, 0.0, 1.0);
    return t * t;
}

// The part of a uniform light that the specular lobe reflects, with all the bounces.
[[nodiscard]] inline DVec3 specularAlbedo(const Material& material, double nDotV)
{
    const glm::dvec2 entry = dfg(material, nDotV);
    return (material.f0 * entry.x + DVec3(entry.y)) * multipleBounceScale(material.f0, entry);
}

// Jimenez and others 2016, equation 10: the occlusion of the diffuse light with the bounces among surfaces of
// the same diffuse color. The paper takes the larger of the cubic and the occlusion; on a white surface the
// cubic passes 1 by 1e-4, and is cut there.
[[nodiscard]] inline DVec3 multiBounceOcclusion(double occlusion, const DVec3& diffuseColor)
{
    DVec3 result(0.0);
    for (glm::length_t channel = 0; channel < 3; ++channel)
    {
        const double color = diffuseColor[channel];
        const double cubic = (2.0404 * color - 0.3324) * std::pow(occlusion, 3.0) +
                             (-4.7951 * color + 0.6417) * std::pow(occlusion, 2.0) +
                             (2.7552 * color + 0.6903) * occlusion;
        result[channel] = std::min(std::max(cubic, occlusion), 1.0);
    }
    return result;
}

// Lagarde and de Rousiers 2014, listing 26: the occlusion of the specular light.
[[nodiscard]] inline double specularOcclusion(double occlusion, double nDotV, double alpha)
{
    const double exponent = std::exp2(-16.0 * alpha - 1.0);
    return std::clamp(std::pow(nDotV + occlusion, exponent) - 1.0 + occlusion, 0.0, 1.0);
}

// The light toward v from a uniform environment of `luminance` cd/m², of which `occlusion` is the part that
// nothing hides.
[[nodiscard]] inline DVec3 ambientRadiance(const Material& material, const DVec3& n, const DVec3& v,
                                           double luminance, double occlusion = 1.0,
                                           bool multipleBounces = false)
{
    const double nDotV = std::max(glm::dot(n, v), kMinNDotV);
    const DVec3 specular = specularAlbedo(material, nDotV);
    const DVec3 diffuseOcclusion =
        multipleBounces ? multiBounceOcclusion(occlusion, material.diffuseColor) : DVec3(occlusion);
    return (material.diffuseColor * (DVec3(1.0) - specular) * diffuseOcclusion +
            specular * specularOcclusion(occlusion, nDotV, material.alpha)) *
           luminance;
}

// The light a point at `position`, with unit normal n, sends toward v (a unit vector toward the camera) from
// one light: f(l, v) × intensity × falloffs × n·l.
[[nodiscard]] inline DVec3 lightRadiance(const Material& material, const render::RenderLight& light,
                                         const DVec3& position, const DVec3& n, const DVec3& v)
{
    DVec3 l(0.0);
    double attenuation = 1.0;
    if (light.type == assets::LightType::Directional)
    {
        l = -glm::normalize(DVec3(light.direction));
    }
    else
    {
        const DVec3 offset = DVec3(light.position) - position;
        const double distanceSquared = glm::dot(offset, offset);
        l = offset / std::sqrt(distanceSquared);
        attenuation = distanceAttenuation(distanceSquared, static_cast<double>(light.range));
        if (light.type == assets::LightType::Spot)
        {
            attenuation *= spotAttenuation(glm::dot(glm::normalize(DVec3(light.direction)), -l),
                                           static_cast<double>(light.innerConeAngle),
                                           static_cast<double>(light.outerConeAngle));
        }
    }
    const double nDotL = glm::dot(n, l);
    if (nDotL <= 0.0 || attenuation <= 0.0)
    {
        return DVec3(0.0);
    }
    return evaluate(material, n, l, v) * DVec3(light.color) * static_cast<double>(light.intensity) *
           (attenuation * nDotL);
}

} // namespace kay::tests::brdf
