// SPDX-License-Identifier: MIT
// The BRDF of glTF 2.0 (Appendix B, metallic-roughness), the falloff of the lights of KHR_lights_punctual and
// a uniform ambient light with its occlusion. Import it with `import common.brdf;`. Units (ARCHITECTURE.md §4):
// light in candela and lux, luminance in cd/m². tests/render/BrdfTests.cpp checks every function against a C++
// reference, on the GPU through tests/shaders/brdf_test.slang.
module brdf;

import common.math;

// Smallest perceptual roughness, as in Filament: with a point light, a perfectly smooth surface would have
// an infinitely bright and infinitely small highlight.
public static const float kMinPerceptualRoughness = 0.045;
// Reflectance at normal incidence of the dielectrics of glTF (index of refraction 1.5).
public static const float kDielectricF0 = 0.04;
// Smallest cosine between the normal and the view: normals that face away from the camera, bent by a normal
// map or by interpolation, are lit as if almost at grazing angle instead of making the BRDF divide by zero.
public static const float kMinNDotV = 1e-4;
// Smallest squared distance of a point or spot light, in m²: 1 cm, so the falloff stays finite.
public static const float kMinDistanceSquared = 1e-4;

// A material as the BRDF sees it, from the values of the G-buffer (brdfMaterial).
public struct BrdfMaterial
{
    public float3 diffuseColor;       // base color × (1 − metallic)
    public float3 f0;                 // reflectance at normal incidence: mix(0.04, base color, metallic)
    public float perceptualRoughness; // between kMinPerceptualRoughness and 1
    public float alpha;               // perceptualRoughness², the α of the GGX distribution
};

public BrdfMaterial brdfMaterial(float3 baseColor, float metallic, float perceptualRoughness)
{
    BrdfMaterial material;
    material.diffuseColor = baseColor * (1.0 - metallic);
    material.f0 = lerp(float3(kDielectricF0), baseColor, metallic);
    material.perceptualRoughness = clamp(perceptualRoughness, kMinPerceptualRoughness, 1.0);
    material.alpha = material.perceptualRoughness * material.perceptualRoughness;
    return material;
}

// Schlick's approximation of the Fresnel reflectance: f0 at normal incidence, 1 at grazing angle.
public float3 fresnelSchlick(float3 f0, float vDotH)
{
    let x = 1.0 - vDotH;
    let x2 = x * x;
    return f0 + (1.0 - f0) * (x2 * x2 * x);
}

// The GGX (Trowbridge-Reitz) distribution of the microfacet normals h, in 1/sr. `oneMinusNDotHSquared` is
// 1 − (n·h)², which the caller computes as |n × h|²: from n·h alone it would lose its precision near the
// peak of smooth surfaces, where it matters.
public float distributionGgx(float nDotH, float oneMinusNDotHSquared, float alpha)
{
    let a2 = alpha * alpha;
    let d = nDotH * nDotH * a2 + oneMinusNDotHSquared; // (n·h)² (α² − 1) + 1
    return a2 / (kPi * d * d);
}

// The view's or the light's term of the height-correlated Smith visibility for GGX: √((n·x)² (1 − α²) + α²),
// with x the view or the light.
public float smithGgxTerm(float nDotX, float alpha)
{
    let a2 = alpha * alpha;
    return sqrt(nDotX * nDotX * (1.0 - a2) + a2);
}

// The visibility term of the height-correlated Smith masking-shadowing function for GGX: G / (4 (n·l)(n·v)),
// as glTF defines it.
public float visibilitySmithGgxCorrelated(float nDotV, float nDotL, float alpha)
{
    return 0.5 / (nDotL * smithGgxTerm(nDotV, alpha) + nDotV * smithGgxTerm(nDotL, alpha));
}

// The fraction of a uniform environment's light that the specular lobe reflects, when each ray bounces once
// among the microfacets: the split sum of Karis. `dfg` holds its two numbers for the view and the roughness,
// from the table of render::DfgTable.
public float3 singleBounceAlbedo(float3 f0, float2 dfg)
{
    return f0 * dfg.x + dfg.y;
}

// What the specular lobe is multiplied by to get back the light that the other bounces carry: glTF's lobe counts
// the first one alone, and a white metal at roughness 1 would reflect less than half of the light. With it a
// white metal reflects all of it, and a colored one gets more saturated as it gets rougher (Fdez-Agüera, "A
// Multiple-Scattering Microfacet Model for Real-Time Image-based Lighting", 2019, in the simpler form of
// Filament). On a dielectric it changes little: 2% at most at normal incidence.
public float3 multipleBounceScale(float3 f0, float2 dfg)
{
    return 1.0 + f0 * (1.0 / max(dfg.x + dfg.y, 1e-3) - 1.0);
}

// What the BRDF needs of the view alone: the same for every light of a point, so a pass that adds many
// lights computes it once (brdfView) and evaluates each light with it. On the RTX 4060 it saves about 4% of
// the pass "Lighting" with 32 lights.
public struct BrdfView
{
    public float3 normal;        // n, unit
    public float3 toCamera;      // v, unit
    public float nDotV;          // at least kMinNDotV
    public float smithTermV;     // smithGgxTerm of the view
    public float3 specularScale; // multipleBounceScale
};

// The cosine between the normal and the view, as the table of the DFG term and the BRDF want it.
public float viewCosine(float3 n, float3 v)
{
    return max(dot(n, v), kMinNDotV);
}

// `dfg` is the entry of the table for viewCosine(n, v) and the material's roughness.
public BrdfView brdfView(BrdfMaterial material, float3 n, float3 v, float2 dfg)
{
    BrdfView view;
    view.normal = n;
    view.toCamera = v;
    view.nDotV = viewCosine(n, v);
    view.smithTermV = smithGgxTerm(view.nDotV, material.alpha);
    view.specularScale = multipleBounceScale(material.f0, dfg);
    return view;
}

// The BRDF f(l, v) of glTF 2.0, in 1/sr: a Lambertian diffuse lobe, weighted by the light the specular lobe
// does not reflect, plus the GGX specular lobe:
//   f = (1 − F) × diffuseColor / π + F × D × V × multipleBounceScale
// l is the unit vector toward the light. Light below the surface (n·l ≤ 0) gives a finite value that the
// caller multiplies by n·l = 0. The last factor is ours: the specification leaves it to who implements it.
public float3 evaluateBrdf(BrdfMaterial material, BrdfView view, float3 l)
{
    let n = view.normal;
    let v = view.toCamera;
    // l + v is zero only for a light exactly behind the camera's line of sight: then any h will do.
    let sum = l + v;
    let sumSquared = dot(sum, sum);
    let h = sumSquared > 1e-12 ? sum * rsqrt(sumSquared) : n;
    let nDotL = saturate(dot(n, l));
    let nDotH = saturate(dot(n, h));
    let vDotH = saturate(dot(v, h));
    let nCrossH = cross(n, h);
    let fresnel = fresnelSchlick(material.f0, vDotH);
    // visibilitySmithGgxCorrelated, with the view's term already computed.
    let visibility = 0.5 / (nDotL * view.smithTermV + view.nDotV * smithGgxTerm(nDotL, material.alpha));
    let specular = distributionGgx(nDotH, dot(nCrossH, nCrossH), material.alpha) * visibility;
    return (1.0 - fresnel) * material.diffuseColor * (1.0 / kPi) + fresnel * view.specularScale * specular;
}

// The falloff of a point or spot light with the distance (KHR_lights_punctual): the inverse square, brought
// smoothly to zero at the light's range,
//   max(min(1 − (d / range)⁴, 1), 0) / d²
// `invRangeSquared` is 1 / range², or 0 for a light without a range. The result times the intensity in
// candela is the illuminance in lux on a surface facing the light.
public float distanceAttenuation(float distanceSquared, float invRangeSquared)
{
    let ratioSquared = distanceSquared * invRangeSquared; // (d / range)²
    let window = saturate(1.0 - ratioSquared * ratioSquared);
    return window / max(distanceSquared, kMinDistanceSquared);
}

// The angular falloff of a spot light (KHR_lights_punctual): 1 inside the inner cone, 0 outside the outer
// one, a smooth step between them. `cosAngle` is the cosine of the angle between the spot's axis and the
// direction from the light to the point; with c the cosine of a cone's half-angle,
//   spotScale = 1 / max(c_inner − c_outer, 0.001),  spotOffset = −c_outer × spotScale.
// Scale 0 and offset 1 give 1 everywhere: a point light.
public float spotAttenuation(float cosAngle, float spotScale, float spotOffset)
{
    let attenuation = saturate(cosAngle * spotScale + spotOffset);
    return attenuation * attenuation;
}

// The fraction of a uniform environment's light that the specular lobe reflects, with all the bounces.
public float3 specularAlbedo(float3 f0, float2 dfg)
{
    return singleBounceAlbedo(f0, dfg) * multipleBounceScale(f0, dfg);
}

// The occlusion of the diffuse ambient light once the light that bounces among the surfaces around is counted:
// the fit of Jimenez, Wu, Pesce and Jarabo ("Practical Real-Time Strategies for Accurate Indirect Occlusion",
// 2016), a cubic in `occlusion` that assumes surfaces around of the same `diffuseColor`. The surfaces that
// hide the light send some of it back, more the lighter they are: the result is between `occlusion` and 1,
// and on a black surface it is almost `occlusion`.
public float3 multiBounceOcclusion(float occlusion, float3 diffuseColor)
{
    let a = 2.0404 * diffuseColor - 0.3324;
    let b = -4.7951 * diffuseColor + 0.6417;
    let c = 2.7552 * diffuseColor + 0.6903;
    return clamp(((occlusion * a + b) * occlusion + c) * occlusion, float3(occlusion), float3(1.0));
}

// The occlusion of the specular ambient light, from the one of the diffuse light: the fit of Lagarde and
// de Rousiers ("Moving Frostbite to Physically Based Rendering", 2014). With no occlusion it is 1; a smooth
// surface seen from the front, which reflects what is in front of it, keeps more light than a rough one.
public float specularOcclusion(float occlusion, float nDotV, float alpha)
{
    return saturate(pow(nDotV + occlusion, exp2(-16.0 * alpha - 1.0)) - 1.0 + occlusion);
}

// The light a surface sends toward v from what is all around it, whose luminance is `luminance`, in cd/m²: the
// same from every direction for the diffuse part, and `reflected` from where the specular lobe looks. `occlusion`
// is the part that nothing hides: 1 for all of it. Like the specular lobe and the diffuse one of
// evaluateBrdf, the diffuse part gets the light the specular part does not reflect: with no occlusion a white
// surface sends back exactly the luminance of a white environment (the white furnace test), a metal only its
// specular part. `multipleBounces` adds the light that the surfaces around send back
// (multiBounceOcclusion). `dfg` is that of brdfView.
public float3 ambientRadiance(BrdfMaterial material, float nDotV, float2 dfg, float3 luminance, float3 reflected,
                              float occlusion, bool multipleBounces)
{
    let specular = specularAlbedo(material.f0, dfg);
    let diffuseOcclusion =
        multipleBounces ? multiBounceOcclusion(occlusion, material.diffuseColor) : float3(occlusion);
    return material.diffuseColor * (1.0 - specular) * diffuseOcclusion * luminance +
           specular * specularOcclusion(occlusion, nDotV, material.alpha) * reflected;
}
