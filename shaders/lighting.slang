// SPDX-License-Identifier: MIT
// The lighting pass (render::LightingPass): a full-screen triangle that adds to hdr the light the surfaces of
// the G-buffer send toward the camera, from the lights and from a uniform ambient light, with the BRDF of
// common/brdf.slang. Of the point and spot lights a pixel computes only those that reach its cluster, when
// the pass "LightClusters" has made the lists (common/clusters.slang). Additive blending sums it onto the
// emitted light that the G-buffer pass wrote. Where nothing was drawn (depth 0, the far plane at infinity) it
// adds nothing. Two occlusions darken the ambient light, and only that: the one of the material's map and the
// one computed every frame (shaders/ambient_occlusion.slang). One spot light can cast a shadow, through the
// shadow map that the pass "Shadow" draws (shaders/shadow.slang). With a multisampled G-buffer (MSAA) two
// other passes write all of hdr: psMainMultisampled computes every pixel from its sample 0 and marks those on
// the edges (common/msaa.slang), psMainEdges computes those sample by sample. The vertex shaders are in
// lighting_vertex.slang.

import common.bindless;
import common.brdf;
import common.clusters;
import common.exposure;
import common.frame;
import common.gbuffer;
import common.msaa;

// Values of Light::type.
static const uint kLightDirectional = 0;
static const uint kLightPoint = 1;
static const uint kLightSpot = 2;

// Scalar layout, 52 bytes. Mirrored by GpuLight in engine/render/src/GpuTypes.h, which fills it from a
// render::RenderLight.
struct Light
{
    float3 position;       // 0: world space, meters; point and spot lights
    float invRangeSquared; // 12: 1 / range², 0 for a light without a range
    float3 direction;      // 16: unit vector the light shines along; spot and directional lights
    float spotScale;       // 28: spotAttenuation's; 0 for the other lights
    float3 intensity;      // 32: linear color × intensity: candela, lux for a directional light
    float spotOffset;      // 44: spotAttenuation's; 1 for the other lights
    uint type;             // 48: kLight*
};

// Values of Shadow::filter (render::ShadowFilter).
static const uint kShadowFilterPcf3x3 = 0;
static const uint kShadowFilterSingle = 1;

// Value of PushConstants::shadowLight when no light casts a shadow.
static const uint kNoShadow = 0xFFFFFFFF;

// Scalar layout, 80 bytes. Mirrored by GpuShadow in engine/render/src/GpuTypes.h: the shadow map of the light
// that casts the shadow.
struct Shadow
{
    float4x4 shadowFromWorld; // 0: the light's view and projection, with which the shadow map was drawn
    uint shadowMap;           // 64: Device::textureIndex of the shadow map
    uint filter;              // 68: kShadowFilter*
    float normalOffset;       // 72: meters along the normal for each meter of distance from the light
    float texelSize;          // 76: one texel of the shadow map, in texture coordinates
};

// Bits of PushConstants::flags.
static const uint kFlagEverySample = 1; // with MSAA every pixel is an edge, computed sample by sample

// Scalar layout, 100 bytes: frame at 0, lights at 8, lightCount at 16, albedo at 20, normal at 24, material
// at 28, depth at 32, ambientOcclusion at 36, ambientLuminance at 40, multipleBounces at 44, shadow at 48,
// shadowLight at 56, emitted at 60, samples at 64, exposure at 68, flags at 72, clusterMaxLights at 76,
// clusters at 80, directionalLights at 88, directionalCount at 96. Mirrored by LightingPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame;  // the constants of the frame that drew the G-buffer: camera and image size
    Light* lights;          // this frame's lights
    uint lightCount;        // at most render::LightingPass::kMaxLights
    uint albedo;            // Device::textureIndex of each target of the G-buffer: multisampled ones with
    uint normal;            // psMainMultisampled, the depth too
    uint material;
    uint depth;
    uint ambientOcclusion;  // Device::textureIndex of the filtered ambient occlusion, or kNoTexture for none
    float ambientLuminance; // cd/m², the same in every direction
    uint multipleBounces;   // 1: the occluded surfaces get the light that bounces around them
    Shadow* shadow;         // read only when shadowLight names a light
    uint shadowLight;       // the light that casts the shadow, into lights; kNoShadow for none
    uint emitted;           // with MSAA: the multisampled target with the emitted light
    uint samples;           // with MSAA: of the G-buffer, 2, 4 or 8
    float exposure;         // with MSAA: of the frame before, for the weights of the samples of an edge
    uint flags;             // kFlag*
    uint clusterMaxLights;   // that a list holds; 0: no clusters, every pixel computes all the lights
    uint* clusters;          // the lists of the clusters: indices into lights (common/clusters.slang)
    uint* directionalLights; // the directional lights, which no list has: indices into lights
    uint directionalCount;
};

[[vk::push_constant]]
PushConstants pushConstants;

// The depth that psMainMultisampled writes into the mask of the edges. The triangle of vsMainEdges is between
// the two: with the test Less, only the edges let psMainEdges run.
static const float kEdgeDepth = 1.0;
static const float kNotEdgeDepth = 0.0;

// One sample of the G-buffer, read and decoded: everything the light of a point depends on.
struct GBufferSample
{
    float3 position;    // world space, meters
    float3 normal;      // world space, unit
    float3 baseColor;   // linear
    float occlusion;    // of the ambient light: 1 where nothing hides it
    float roughness;    // perceptual
    float metallic;
};

// How much of the light of the light that casts the shadow reaches a sample: 1 lit, 0 in shadow, in between
// on the edges, which the filter softens. Points outside the shadow map are lit.
float shadowFactor(GBufferSample sample, Light light)
{
    let shadow = pushConstants.shadow;
    // The point moved along its normal by about one texel of the shadow map at its distance from the light:
    // a surface at a grazing angle to the light does not shadow itself (acne).
    let distance = max(dot(sample.position - light.position, light.direction), 0.0);
    let position = sample.position + sample.normal * (shadow->normalOffset * distance);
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

// The light of one light that a sample sends toward the camera, seen as `view`; `shadowed` for the light that
// casts the shadow.
float3 directRadiance(BrdfMaterial material, BrdfView view, Light light, GBufferSample sample, bool shadowed)
{
    float3 toLight;
    float attenuation = 1.0;
    if (light.type == kLightDirectional)
    {
        toLight = -light.direction;
    }
    else
    {
        let offset = light.position - sample.position;
        let distanceSquared = dot(offset, offset);
        toLight = distanceSquared > 0.0 ? offset * rsqrt(distanceSquared) : sample.normal;
        attenuation = distanceAttenuation(distanceSquared, light.invRangeSquared) *
                      spotAttenuation(dot(light.direction, -toLight), light.spotScale, light.spotOffset);
    }
    let nDotL = dot(sample.normal, toLight);
    if (nDotL <= 0.0 || attenuation <= 0.0)
    {
        return float3(0.0); // behind the surface, beyond the range or outside the cone
    }
    if (shadowed)
    {
        attenuation *= shadowFactor(sample, light);
        if (attenuation <= 0.0)
        {
            return float3(0.0);
        }
    }
    return evaluateBrdf(material, view, toLight) * light.intensity * (attenuation * nDotL);
}

// `start` plus the light of the point and spot lights of a cluster, whose list starts at `list`, that a sample
// sends toward the camera. The sum goes on from `start`, and not from 0, so that it adds the lights in the order
// of the loop over all of them: the same image, to the last bit.
float3 addClusterLights(float3 start, BrdfMaterial material, BrdfView view, GBufferSample sample, uint list)
{
    var radiance = start;
    let count = pushConstants.clusters[list];
    for (uint i = 1; i <= count; ++i)
    {
        let light = pushConstants.clusters[list + i];
        radiance += directRadiance(material, view, pushConstants.lights[light], sample,
                                   light == pushConstants.shadowLight);
    }
    return radiance;
}

// The light a sample sends toward the camera, from the lights and from the ambient light: what the pass adds
// to hdr. Apart from the reading of the targets, so that with MSAA (M6.6) the pass can call it for every
// sample of the pixels on the edges. With the clusters, `list` is where the list of the sample's one starts.
float3 shadeSample(GBufferSample sample, float3 cameraPosition, uint list)
{
    let material = brdfMaterial(sample.baseColor, sample.metallic, sample.roughness);
    let toCamera = normalize(cameraPosition - sample.position);
    // What the BRDF needs of the view, once for all the lights.
    let view = brdfView(material, sample.normal, toCamera);
    var radiance = ambientRadiance(material, sample.normal, toCamera, pushConstants.ambientLuminance,
                                   sample.occlusion, pushConstants.multipleBounces != 0);
    if (pushConstants.clusterMaxLights == 0)
    {
        for (uint i = 0; i < pushConstants.lightCount; ++i)
        {
            radiance +=
                directRadiance(material, view, pushConstants.lights[i], sample, i == pushConstants.shadowLight);
        }
        return radiance;
    }
    for (uint i = 0; i < pushConstants.directionalCount; ++i)
    {
        let light = pushConstants.directionalLights[i];
        radiance += directRadiance(material, view, pushConstants.lights[light], sample, false);
    }
    // The GPU computes many pixels together, 64 on AMD, and almost always they are all in one cluster. Then the
    // list is the same for all, and saying so to the compiler makes it read each light once instead of once a
    // pixel: a quarter less of the pass's time (Docs/ottimizzazioni.md).
    if (WaveActiveAllEqual(list))
    {
        return addClusterLights(radiance, material, view, sample, WaveReadLaneFirst(list));
    }
    return addClusterLights(radiance, material, view, sample, list);
}

// The world-space point of the pixel whose center is `pixel` (SV_Position) at reversed-Z depth `depth`: the
// inverse of the camera's view and projection applied to the clip-space point. The viewport is flipped, so
// row 0 is the top of the image, +1 in normalized device coordinates.
float3 worldPosition(float2 pixel, float depth)
{
    let frame = pushConstants.frame;
    let uv = pixel / float2(frame->sceneSize);
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    let world = mul(frame->worldFromClip, clip);
    return world.xyz / world.w;
}

// The light that sample `sampleIndex` of the pixel at `texel` sends toward the camera, whose depth `depth` is
// not the background: its targets read, from gTexturesMultisampled when `multisampled`. `position` is where the
// sample lies in the image, in pixels from the top-left corner (SV_Position for one sample).
float3 sampleRadiance(int2 texel, float2 position, uint sampleIndex, float depth, bool multisampled)
{
    let albedo = loadSample(pushConstants.albedo, texel, sampleIndex, multisampled);
    let material = loadSample(pushConstants.material, texel, sampleIndex, multisampled);
    GBufferSample sample;
    sample.position = worldPosition(position, depth);
    sample.normal = octahedralDecode(loadSample(pushConstants.normal, texel, sampleIndex, multisampled).xy);
    sample.baseColor = albedo.rgb;
    // The map's occlusion in the alpha of albedo, and the computed one, of the whole pixel. The darker of the
    // two, as in Filament: both see the same corners, and the product would darken them twice.
    sample.occlusion = albedo.a;
    if (pushConstants.ambientOcclusion != kNoTexture)
    {
        sample.occlusion =
            min(sample.occlusion, gTextures[pushConstants.ambientOcclusion].Load(int3(texel, 0)).r);
    }
    sample.roughness = material.r;
    sample.metallic = material.g;
    let frame = pushConstants.frame;
    let list = clusterList(position, frame->sceneSize, frame->nearPlane / depth, pushConstants.clusterMaxLights);
    return min(shadeSample(sample, frame->cameraPosition, list), kMaxHdr);
}

// The fragment's pixel is the texel of the G-buffer: hdr has the same size.
[shader("fragment")]
float4 psMain(float4 position : SV_Position) : SV_Target0
{
    let depth = gTextures[pushConstants.depth].Load(int3(int2(position.xy), 0)).r;
    if (depth == 0.0)
    {
        discard; // nothing drawn here: hdr keeps the background
    }
    // Alpha 0: additive blending leaves hdr's alpha as it is.
    return float4(sampleRadiance(int2(position.xy), position.xy, 0, depth, false), 0.0);
}

// All the light of sample `sampleIndex` of the pixel at `texel`: the emitted light the pass "GBuffer" wrote, or
// the background, and the reflected light.
float3 sampleColor(int2 texel, uint sampleIndex)
{
    let emitted = gTexturesMultisampled[pushConstants.emitted].Load(texel, int(sampleIndex)).rgb;
    let depth = gTexturesMultisampled[pushConstants.depth].Load(texel, int(sampleIndex)).r;
    if (depth == 0.0)
    {
        return emitted; // the background
    }
    let position = float2(texel) + samplePosition(pushConstants.samples, sampleIndex);
    return min(emitted + sampleRadiance(texel, position, sampleIndex, depth, true), kMaxHdr);
}

// The weight of a sample of an edge in the average of its pixel: the inverse of its brightness on the screen,
// as in the TAA (Karis), so that a very bright sample does not outweigh the others, and the edges of the lamps
// stay smooth once tonemapped.
float sampleWeight(float3 color)
{
    return 1.0 / (1.0 + luminanceOf(color) * pushConstants.exposure);
}

struct MultisampledOutput
{
    float4 color : SV_Target0;
    float edge : SV_Depth; // kEdgeDepth on the edges, kNotEdgeDepth elsewhere
};

// With a multisampled G-buffer, the first of two passes: hdr, of one sample, gets all the light of each pixel
// as its sample 0 sees it, without blending, and the mask of the edges, a depth target of one sample, marks
// the pixels whose samples may hold different surfaces.
[shader("fragment")]
MultisampledOutput psMainMultisampled(float4 position : SV_Position)
{
    let texel = int2(position.xy);
    MultisampledGBuffer gbuffer;
    gbuffer.albedo = pushConstants.albedo;
    gbuffer.normal = pushConstants.normal;
    gbuffer.material = pushConstants.material;
    gbuffer.depth = pushConstants.depth;
    gbuffer.samples = pushConstants.samples;
    MultisampledOutput output;
    output.color = float4(sampleColor(texel, 0), 1.0);
    let edge = (pushConstants.flags & kFlagEverySample) != 0 || isEdgePixel(gbuffer, texel);
    output.edge = edge ? kEdgeDepth : kNotEdgeDepth;
    return output;
}

// The second pass: the pixels on the edges, and only those, which the depth test lets through before the
// shader runs, get the average of all their samples. Apart from the first pass, so that the waves of this one
// hold only pixels on the edges: in one pass, a wave with one of them would wait for its samples, and the waves
// on the edges, many more than the pixels, would cost as much as all of them computed sample by sample.
[shader("fragment")]
[earlydepthstencil]
float4 psMainEdges(float4 position : SV_Position) : SV_Target0
{
    let texel = int2(position.xy);
    var sum = float3(0.0);
    var weightSum = 0.0;
    for (uint i = 0; i < pushConstants.samples; ++i)
    {
        let color = sampleColor(texel, i);
        let weight = sampleWeight(color);
        sum += color * weight;
        weightSum += weight;
    }
    return float4(sum / weightSum, 1.0);
}
