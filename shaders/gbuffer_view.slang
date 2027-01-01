// SPDX-License-Identifier: MIT
// The view of the G-buffer (render::GBufferViewPass): draws one target of the G-buffer, or the ambient
// occlusion computed from it, as an image to look at, at the size of the G-buffer, one pixel per texel. The
// program shows that image in place of the final one, to check what the passes before "Lighting" wrote. Where
// the G-buffer pass drew nothing (depth 0, the far plane at infinity) every view but the depth is black. With a
// multisampled G-buffer (MSAA) it shows sample 0 of each pixel, which is also the one the depth keeps.

import common.bindless;
import common.clusters;
import common.frame;
import common.gbuffer;
import common.math;
import common.msaa;

// What psMain shows: the values of render::GBufferView.
static const uint kViewAlbedo = 1;
static const uint kViewMapOcclusion = 2;
static const uint kViewAmbientOcclusion = 3;
static const uint kViewNormal = 4;
static const uint kViewRoughness = 5;
static const uint kViewMetallic = 6;
static const uint kViewDepth = 7;
static const uint kViewShadowMap = 8;
static const uint kViewVelocity = 9;
static const uint kViewMsaaEdges = 10;
static const uint kViewLightCount = 11;
static const uint kViewLightmap = 13;

// The movement, in pixels a frame, that kViewVelocity shows with full red or green (render::kVelocityViewPixels).
static const float kVelocityViewPixels = 8.0;

// Scalar layout, 80 bytes: frame at 0, albedo at 8, normal at 12, material at 16, depth at 20,
// ambientOcclusion at 24, view at 28, depthRange at 32, shadowMap at 36, shadowNearPlane at 40, velocity at 44,
// samples at 48, multisampledDepth at 52, clusters at 56, clusterMaxLights at 64, lightCount at 68, indirect at
// 72, unused at 76. Mirrored by GBufferViewPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // the constants of the frame that drew the G-buffer: its near plane
    uint albedo;           // Device::textureIndex of each target
    uint normal;
    uint material;
    uint depth;
    uint ambientOcclusion; // the same of the filtered ambient occlusion, or kNoTexture when it is turned off
    uint view;             // kView*
    float depthRange;      // distance shown white by kViewDepth and kViewShadowMap, in meters
    uint shadowMap;        // Device::textureIndex of the shadow map, or kNoTexture when there is none
    float shadowNearPlane; // the near plane of the light's projection, in meters
    uint velocity;         // Device::textureIndex of the velocity target, or kNoTexture when it is not computed
    // Of the G-buffer: with more than 1, albedo, normal, material and velocity are multisampled, and depth is
    // their sample 0, resolved.
    uint samples;
    uint multisampledDepth; // Device::textureIndex of the multisampled depth, or kNoTexture with one sample
    uint* clusters;         // the lists of the clusters (common/clusters.slang)
    uint clusterMaxLights;  // that a list holds; 0: no clusters
    uint lightCount;        // the lights that every pixel computes, besides those of its cluster
    uint indirect;          // Device::textureIndex of the light of the lightmaps, or kNoTexture without them
    uint unused;
};

[[vk::push_constant]]
PushConstants pushConstants;

// Draw 3 vertices with no vertex buffer and culling disabled: one triangle that covers the viewport (the
// same as shaders/tonemap.slang). psMain reads the targets by pixel, so it needs no texture coordinates.
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

// A value the screen must show as it is, such as a roughness of 0.5 as middle gray (128): the target holds
// linear colors, which the program's sRGB output encodes on the way to the display, so the value is decoded
// first.
float4 shown(float3 value)
{
    return float4(srgbToLinear(saturate(value)), 1.0);
}

// The color of a number of lights: black for none, then blue for 1, green for 4, yellow for 16, red for 64 and
// more, blended in between.
float3 lightCountColor(uint count)
{
    if (count == 0)
    {
        return float3(0.0);
    }
    static const float3 kStops[4] = { float3(0.0, 0.0, 1.0), float3(0.0, 1.0, 0.0), float3(1.0, 1.0, 0.0),
                                      float3(1.0, 0.0, 0.0) };
    let position = min(0.5 * log2(float(count)), 3.0);
    let stop = min(uint(position), 2u);
    return lerp(kStops[stop], kStops[stop + 1], position - float(stop));
}

// Sample 0 of the pixel at `texel` of target `textureIndex`, multisampled or not.
float4 load(uint textureIndex, int2 texel)
{
    return loadSample(textureIndex, texel, 0, pushConstants.samples > 1);
}

// The fragment's pixel is the texel of the targets: they have the same size.
[shader("fragment")]
float4 psMain(float4 position : SV_Position) : SV_Target0
{
    let pixel = int2(position.xy);
    let texel = int3(pixel, 0);
    let depth = gTextures[pushConstants.depth].Load(texel).r;
    if (pushConstants.view == kViewMsaaEdges)
    {
        // Red where the pass "Lighting" computes every sample; elsewhere the albedo, darkened, to tell where
        // the pixel is. Without MSAA there are no such pixels.
        if (pushConstants.samples > 1)
        {
            MultisampledGBuffer gbuffer;
            gbuffer.albedo = pushConstants.albedo;
            gbuffer.normal = pushConstants.normal;
            gbuffer.material = pushConstants.material;
            gbuffer.depth = pushConstants.multisampledDepth;
            gbuffer.samples = pushConstants.samples;
            if (isEdgePixel(gbuffer, pixel))
            {
                return float4(1.0, 0.0, 0.0, 1.0);
            }
        }
        return float4(depth > 0.0 ? load(pushConstants.albedo, pixel).rgb * 0.1 : float3(0.0), 1.0);
    }
    if (pushConstants.view == kViewDepth)
    {
        // Reversed Z with the far plane at infinity (math::perspectiveReverseZ). Where nothing was drawn
        // the depth is 0, the distance infinite, and the pixel white.
        let distance = depth > 0.0 ? pushConstants.frame->nearPlane / depth : pushConstants.depthRange;
        return shown(float3(distance / pushConstants.depthRange));
    }
    if (pushConstants.view == kViewShadowMap)
    {
        // The distances the light sees, along its axis, stretched over the image and gray as in kViewDepth.
        // Without a shadow map, white: nothing casts a shadow.
        if (pushConstants.shadowMap == kNoTexture)
        {
            return shown(float3(1.0));
        }
        let uv = position.xy / float2(pushConstants.frame->sceneSize);
        let shadowDepth =
            gTextures[pushConstants.shadowMap].SampleLevel(gSamplers[kSamplerNearestClamp], uv, 0.0).r;
        let distance =
            shadowDepth > 0.0 ? pushConstants.shadowNearPlane / shadowDepth : pushConstants.depthRange;
        return shown(float3(distance / pushConstants.depthRange));
    }
    if (depth == 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0); // nothing drawn here
    }
    switch (pushConstants.view)
    {
        case kViewAlbedo:
            // Sampling the sRGB target has decoded it: the output encodes it again, and the screen shows the
            // stored colors.
            return float4(load(pushConstants.albedo, pixel).rgb, 1.0);
        case kViewMapOcclusion:
            return shown(float3(load(pushConstants.albedo, pixel).a));
        case kViewAmbientOcclusion:
            // Turned off, nothing is occluded: white.
            return shown(float3(pushConstants.ambientOcclusion != kNoTexture
                                    ? gTextures[pushConstants.ambientOcclusion].Load(texel).r
                                    : 1.0));
        case kViewNormal:
        {
            let normal = octahedralDecode(load(pushConstants.normal, pixel).xy);
            return shown(normal * 0.5 + 0.5);
        }
        case kViewRoughness:
            return shown(float3(load(pushConstants.material, pixel).r));
        case kViewMetallic:
            return shown(float3(load(pushConstants.material, pixel).g));
        case kViewVelocity:
        {
            // In pixels a frame, x right and y down: red and green around middle gray. Without the target,
            // middle gray: nothing moves.
            if (pushConstants.velocity == kNoTexture)
            {
                return shown(float3(0.5));
            }
            let pixels = load(pushConstants.velocity, pixel).xy * float2(pushConstants.frame->sceneSize);
            return shown(float3(0.5 + 0.5 * pixels / kVelocityViewPixels, 0.5));
        }
        case kViewLightCount:
        {
            var count = pushConstants.lightCount;
            if (pushConstants.clusterMaxLights != 0)
            {
                let frame = pushConstants.frame;
                count += pushConstants.clusters[clusterList(position.xy, frame->sceneSize,
                                                            frame->nearPlane / depth,
                                                            pushConstants.clusterMaxLights)];
            }
            return shown(lightCountColor(count));
        }
        case kViewLightmap:
            // A light, in cd/m²: the program shows it with the exposure and the tonemapping of the final image.
            return float4(pushConstants.indirect != kNoTexture ? load(pushConstants.indirect, pixel).rgb
                                                               : float3(0.0),
                          1.0);
        default:
            return float4(1.0, 0.0, 1.0, 1.0); // an unknown view: magenta
    }
}
