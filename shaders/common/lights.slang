// SPDX-License-Identifier: MIT
// The lights of the frame and what a surface makes of them: the same for the surfaces of the G-buffer
// (shaders/lighting.slang) and for the transparent ones (shaders/forward.slang). The lights, their lists and the
// shadow are those that render::LightingPass puts on the GPU. `import common.lights;`, then
// reflectedRadiance(lights, surface, cameraPosition, list).
//
// Whoever imports it needs a GPU that compares values among the pixels it computes together (subgroups), which
// not every GPU can in a vertex shader: the vertex shaders go into a module of their own
// (rhi::GraphicsPipelineDesc::vertexShader).
module lights;

import common.bindless;
import common.brdf;
import common.clusters;
import common.reflections;

// Values of Light::type.
public static const uint kLightDirectional = 0;
public static const uint kLightPoint = 1;
public static const uint kLightSpot = 2;

// Scalar layout, 52 bytes. Mirrored by GpuLight in engine/render/src/GpuTypes.h, which fills it from a
// render::RenderLight.
public struct Light
{
    public float3 position;       // 0: world space, meters; point and spot lights
    public float invRangeSquared; // 12: 1 / range², 0 for a light without a range
    public float3 direction;      // 16: unit vector the light shines along; spot and directional lights
    public float spotScale;       // 28: spotAttenuation's; 0 for the other lights
    public float3 intensity;      // 32: linear color × intensity: candela, lux for a directional light
    public float spotOffset;      // 44: spotAttenuation's; 1 for the other lights
    public uint type;             // 48: kLight*
};

// Values of Shadow::filter (render::ShadowFilter).
static const uint kShadowFilterPcf3x3 = 0;
static const uint kShadowFilterSingle = 1;

// Value of SceneLights::shadowLight when no light casts a shadow.
public static const uint kNoShadow = 0xFFFFFFFF;

// Scalar layout, 80 bytes. Mirrored by GpuShadow in engine/render/src/GpuTypes.h: the shadow map of the light
// that casts the shadow.
public struct Shadow
{
    public float4x4 shadowFromWorld; // 0: the light's view and projection, with which the shadow map was drawn
    public uint shadowMap;           // 64: Device::textureIndex of the shadow map
    public uint filter;              // 68: kShadowFilter*
    public float normalOffset;       // 72: meters along the normal for each meter of distance from the light
    public float texelSize;          // 76: one texel of the shadow map, in texture coordinates
};

// What the passes that light surfaces need besides the lights, in a buffer. Scalar layout, 96 bytes. Mirrored by
// GpuLightData in engine/render/src/GpuTypes.h.
public struct LightData
{
    public Shadow shadow; // 0: used only when SceneLights::shadowLight names a light
    public uint dfg;      // 80: Device::textureIndex of the table of render::DfgTable
    public uint reflectionCount;         // 84
    public ReflectionProbe* reflections; // 88: those near what the camera sees, the smallest first
};

// All that lights the surfaces of a frame. Scalar layout, 56 bytes: the offsets are in the comments. Mirrored by
// GpuSceneLights in engine/render/src/GpuTypes.h.
public struct SceneLights
{
    public Light* lights;           // 0
    public LightData* data;         // 8
    public uint* clusters;          // 16: the lists of the clusters: indices into lights (common/clusters.slang)
    public uint* directionalLights; // 24: the directional lights, which no list has: indices into lights
    public uint lightCount;         // 32: at most render::LightingPass::kMaxLights
    public uint directionalCount;   // 36
    public uint clusterMaxLights;   // 40: that a list holds; 0: no clusters, every pixel computes all the lights
    public uint shadowLight;        // 44: the light that casts the shadow, into lights; kNoShadow for none
    public float ambientLuminance;  // 48: cd/m², the same in every direction
    public uint multipleBounces;    // 52: 1: the occluded surfaces get the light that bounces around them
};

// A point of a surface: everything its light depends on.
public struct LitSurface
{
    public float3 position;  // world space, meters
    public float3 normal;    // world space, unit
    public float3 baseColor; // linear
    public float3 ambient;   // the luminance of what is around it, in cd/m²: SceneLights::ambientLuminance, or the
                             // one of its lightmap
    public float occlusion;  // of the ambient light: 1 where nothing hides it
    public float roughness;  // perceptual
    public float metallic;
};

// How much of the light of the light that casts the shadow reaches a point: 1 lit, 0 in shadow, in between
// on the edges, which the filter softens. Points outside the shadow map are lit.
float shadowFactor(Shadow* shadow, LitSurface surface, Light light)
{
    // The point moved along its normal by about one texel of the shadow map at its distance from the light:
    // a surface at a grazing angle to the light does not shadow itself (acne).
    let distance = max(dot(surface.position - light.position, light.direction), 0.0);
    let position = surface.position + surface.normal * (shadow->normalOffset * distance);
    let clip = mul(shadow->shadowFromWorld, float4(position, 1.0));
    if (clip.w <= 0.0)
    {
        return 1.0; // behind the light, which does not reach it anyway
    }
    let ndc = clip.xyz / clip.w;
    // The viewport is flipped: row 0 of the shadow map is +1 in normalized device coordinates.
    let uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (shadow->filter == kShadowFilterSingle)
    {
        return compareDepth(shadow->shadowMap, uv, ndc.z);
    }
    // 3 x 3 samples one texel apart, each weighing the 2 x 2 texels around it.
    var lit = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            lit += compareDepth(shadow->shadowMap, uv + float2(float(x), float(y)) * shadow->texelSize, ndc.z);
        }
    }
    return lit / 9.0;
}

// The light of one light that a point sends toward the camera, seen as `view`; `shadowed` for the light that
// casts the shadow, `shadow`.
float3 directRadiance(BrdfMaterial material, BrdfView view, Light light, LitSurface surface, Shadow* shadow,
                      bool shadowed)
{
    float3 toLight;
    float attenuation = 1.0;
    if (light.type == kLightDirectional)
    {
        toLight = -light.direction;
    }
    else
    {
        let offset = light.position - surface.position;
        let distanceSquared = dot(offset, offset);
        toLight = distanceSquared > 0.0 ? offset * rsqrt(distanceSquared) : surface.normal;
        attenuation = distanceAttenuation(distanceSquared, light.invRangeSquared) *
                      spotAttenuation(dot(light.direction, -toLight), light.spotScale, light.spotOffset);
    }
    let nDotL = dot(surface.normal, toLight);
    if (nDotL <= 0.0 || attenuation <= 0.0)
    {
        return float3(0.0); // behind the surface, beyond the range or outside the cone
    }
    if (shadowed)
    {
        attenuation *= shadowFactor(shadow, surface, light);
        if (attenuation <= 0.0)
        {
            return float3(0.0);
        }
    }
    return evaluateBrdf(material, view, toLight) * light.intensity * (attenuation * nDotL);
}

// The entry of the table of render::DfgTable for a view and a roughness, between those around it.
float2 dfgAt(uint table, float nDotV, float perceptualRoughness)
{
    uint width;
    uint height;
    gTextures[table].GetDimensions(width, height);
    let side = float(width);
    let uv = (float2(sqrt(nDotV), perceptualRoughness) * (side - 1.0) + 0.5) / side;
    return gTextures[table].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0).rg;
}

// `start` plus the light of the point and spot lights of a cluster, whose list starts at `list`, that a point
// sends toward the camera. The sum goes on from `start`, and not from 0, so that it adds the lights in the order
// of the loop over all of them: the same image, to the last bit.
float3 addClusterLights(float3 start, SceneLights lights, BrdfMaterial material, BrdfView view, LitSurface surface,
                        uint list)
{
    var radiance = start;
    let count = lights.clusters[list];
    for (uint i = 1; i <= count; ++i)
    {
        let light = lights.clusters[list + i];
        radiance += directRadiance(material, view, lights.lights[light], surface, &lights.data->shadow,
                                   light == lights.shadowLight);
    }
    return radiance;
}

// The light that a point reflects toward the camera, from the lights and from the ambient light. With the
// clusters, `list` is where the list of the point's one starts (common/clusters.slang).
public float3 reflectedRadiance(SceneLights lights, LitSurface surface, float3 cameraPosition, uint list)
{
    let material = brdfMaterial(surface.baseColor, surface.metallic, surface.roughness);
    let toCamera = normalize(cameraPosition - surface.position);
    // What the BRDF needs of the view, once for all the lights.
    let dfg = dfgAt(lights.data->dfg, viewCosine(surface.normal, toCamera), material.perceptualRoughness);
    let view = brdfView(material, surface.normal, toCamera, dfg);
    let reflected = reflectedLight(lights.data->reflections, lights.data->reflectionCount, surface.position,
                                   surface.normal, toCamera, material.perceptualRoughness, surface.ambient);
    var radiance = ambientRadiance(material, view.nDotV, dfg, surface.ambient, reflected, surface.occlusion,
                                   lights.multipleBounces != 0);
    if (lights.clusterMaxLights == 0)
    {
        for (uint i = 0; i < lights.lightCount; ++i)
        {
            radiance +=
                directRadiance(material, view, lights.lights[i], surface, &lights.data->shadow,
                               i == lights.shadowLight);
        }
        return radiance;
    }
    for (uint i = 0; i < lights.directionalCount; ++i)
    {
        let light = lights.directionalLights[i];
        radiance += directRadiance(material, view, lights.lights[light], surface, &lights.data->shadow, false);
    }
    // The GPU computes many pixels together, 64 on AMD, and almost always they are all in one cluster. Then the
    // list is the same for all, and saying so to the compiler makes it read each light once instead of once a
    // pixel: a quarter less of the pass's time (Docs/ottimizzazioni.md).
    if (WaveActiveAllEqual(list))
    {
        return addClusterLights(radiance, lights, material, view, surface, WaveReadLaneFirst(list));
    }
    return addClusterLights(radiance, lights, material, view, surface, list);
}
