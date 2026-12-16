// SPDX-License-Identifier: MIT
// The lighting pass (render::LightingPass): a full-screen triangle that adds to hdr the light the surfaces of
// the G-buffer send toward the camera, from up to 32 lights and from a uniform ambient light, with the BRDF
// of common/brdf.slang. Additive blending sums it onto the emitted light that the G-buffer pass wrote. Where
// nothing was drawn (depth 0, the far plane at infinity) it adds nothing. Two occlusions darken the ambient
// light, and only that: the one of the material's map and the one computed every frame
// (shaders/ambient_occlusion.slang). One spot light can cast a shadow, through the shadow map that the pass
// "Shadow" draws (shaders/shadow.slang).

import common.bindless;
import common.brdf;
import common.frame;
import common.gbuffer;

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

// Scalar layout, 64 bytes: frame at 0, lights at 8, lightCount at 16, albedo at 20, normal at 24, material
// at 28, depth at 32, ambientOcclusion at 36, ambientLuminance at 40, multipleBounces at 44, shadow at 48,
// shadowLight at 56. Mirrored by LightingPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame;  // the constants of the frame that drew the G-buffer: camera and image size
    Light* lights;          // this frame's lights
    uint lightCount;        // at most render::LightingPass::kMaxLights
    uint albedo;            // Device::textureIndex of each target of the G-buffer
    uint normal;
    uint material;
    uint depth;
    uint ambientOcclusion;  // Device::textureIndex of the filtered ambient occlusion, or kNoTexture for none
    float ambientLuminance; // cd/m², the same in every direction
    uint multipleBounces;   // 1: the occluded surfaces get the light that bounces around them
    Shadow* shadow;         // read only when shadowLight names a light
    uint shadowLight;       // the light that casts the shadow, into lights; kNoShadow for none
    uint unused;
};

[[vk::push_constant]]
PushConstants pushConstants;

// Draw 3 vertices with no vertex buffer and culling disabled: one triangle that covers the viewport (the
// same as shaders/tonemap.slang). psMain reads the targets by pixel.
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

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

// The light a sample sends toward the camera, from the lights and from the ambient light: what the pass adds
// to hdr. Apart from the reading of the targets, so that with MSAA (M6.6) the pass can call it for every
// sample of the pixels on the edges.
float3 shadeSample(GBufferSample sample, float3 cameraPosition)
{
    let material = brdfMaterial(sample.baseColor, sample.metallic, sample.roughness);
    let toCamera = normalize(cameraPosition - sample.position);
    // What the BRDF needs of the view, once for all the lights.
    let view = brdfView(material, sample.normal, toCamera);
    var radiance = ambientRadiance(material, sample.normal, toCamera, pushConstants.ambientLuminance,
                                   sample.occlusion, pushConstants.multipleBounces != 0);
    for (uint i = 0; i < pushConstants.lightCount; ++i)
    {
        radiance += directRadiance(material, view, pushConstants.lights[i], sample, i == pushConstants.shadowLight);
    }
    return radiance;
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

// The fragment's pixel is the texel of the G-buffer: hdr has the same size.
[shader("fragment")]
float4 psMain(float4 position : SV_Position) : SV_Target0
{
    let texel = int3(int2(position.xy), 0);
    let depth = gTextures[pushConstants.depth].Load(texel).r;
    if (depth == 0.0)
    {
        discard; // nothing drawn here: hdr keeps the background
    }
    let albedo = gTextures[pushConstants.albedo].Load(texel);
    let material = gTextures[pushConstants.material].Load(texel);
    GBufferSample sample;
    sample.position = worldPosition(position.xy, depth);
    sample.normal = octahedralDecode(gTextures[pushConstants.normal].Load(texel).xy);
    sample.baseColor = albedo.rgb;
    // The map's occlusion in the alpha of albedo, and the computed one. The darker of the two, as in
    // Filament: both see the same corners, and the product would darken them twice.
    sample.occlusion = albedo.a;
    if (pushConstants.ambientOcclusion != kNoTexture)
    {
        sample.occlusion =
            min(sample.occlusion, gTextures[pushConstants.ambientOcclusion].Load(texel).r);
    }
    sample.roughness = material.r;
    sample.metallic = material.g;
    let radiance = min(shadeSample(sample, pushConstants.frame->cameraPosition), kMaxHdr);
    // Alpha 0: additive blending leaves hdr's alpha as it is.
    return float4(radiance, 0.0);
}
