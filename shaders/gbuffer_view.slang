// SPDX-License-Identifier: MIT
// The view of the G-buffer (render::GBufferViewPass): draws one target of the G-buffer, or the ambient
// occlusion computed from it, as an image to look at, at the size of the G-buffer, one pixel per texel. The
// program shows that image in place of the final one, to check what the passes before "Lighting" wrote. Where
// the G-buffer pass drew nothing (depth 0, the far plane at infinity) every view but the depth is black.

import common.bindless;
import common.frame;
import common.gbuffer;
import common.math;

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

// The movement, in pixels a frame, that kViewVelocity shows with full red or green (render::kVelocityViewPixels).
static const float kVelocityViewPixels = 8.0;

// Scalar layout, 48 bytes: frame at 0, albedo at 8, normal at 12, material at 16, depth at 20,
// ambientOcclusion at 24, view at 28, depthRange at 32, shadowMap at 36, shadowNearPlane at 40, velocity at 44.
// Mirrored by GBufferViewPushConstants in engine/render/src/GpuTypes.h.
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

// The fragment's pixel is the texel of the targets: they have the same size.
[shader("fragment")]
float4 psMain(float4 position : SV_Position) : SV_Target0
{
    let texel = int3(int2(position.xy), 0);
    let depth = gTextures[pushConstants.depth].Load(texel).r;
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
            return float4(gTextures[pushConstants.albedo].Load(texel).rgb, 1.0);
        case kViewMapOcclusion:
            return shown(float3(gTextures[pushConstants.albedo].Load(texel).a));
        case kViewAmbientOcclusion:
            // Turned off, nothing is occluded: white.
            return shown(float3(pushConstants.ambientOcclusion != kNoTexture
                                    ? gTextures[pushConstants.ambientOcclusion].Load(texel).r
                                    : 1.0));
        case kViewNormal:
        {
            let normal = octahedralDecode(gTextures[pushConstants.normal].Load(texel).xy);
            return shown(normal * 0.5 + 0.5);
        }
        case kViewRoughness:
            return shown(float3(gTextures[pushConstants.material].Load(texel).r));
        case kViewMetallic:
            return shown(float3(gTextures[pushConstants.material].Load(texel).g));
        case kViewVelocity:
        {
            // In pixels a frame, x right and y down: red and green around middle gray. Without the target,
            // middle gray: nothing moves.
            if (pushConstants.velocity == kNoTexture)
            {
                return shown(float3(0.5));
            }
            let pixels =
                gTextures[pushConstants.velocity].Load(texel).xy * float2(pushConstants.frame->sceneSize);
            return shown(float3(0.5 + 0.5 * pixels / kVelocityViewPixels, 0.5));
        }
        default:
            return float4(1.0, 0.0, 1.0, 1.0); // an unknown view: magenta
    }
}
