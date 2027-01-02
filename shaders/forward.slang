// SPDX-License-Identifier: MIT
// The transparent surfaces (render::TransparentPass): the parts whose material has alpha mode BLEND, drawn
// over the lit image from the farthest to the nearest. Each fragment computes its own light, with the same
// material (common/surface.slang) and the same lights (common/lights.slang) as the opaque surfaces, and
// blends it over what is behind by its alpha (rhi::BlendMode::Premultiplied). As glTF asks, the alpha is how
// much of the pixel the surface covers: it dims the reflections too. The vertex shader is vsMain of
// shaders/gbuffer.slang (rhi::GraphicsPipelineDesc::vertexShader).

import common.clusters;
import common.frame;
import common.gbuffer;
import common.lights;
import common.probes;
import common.surface;

// Scalar layout, 116 bytes: draw at 0, lights at 48, ambientLights at 104, ambientLight at 112. Mirrored by
// ForwardPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    DrawConstants draw;
    SceneLights lights; // of this frame: the ones of the pass "Lighting"
    AmbientLight* ambientLights;
    uint ambientLight; // into ambientLights: in place of SceneLights::ambientLuminance; 0 without one
};

[[vk::push_constant]]
PushConstants pushConstants;

// The light the fragment sends toward the camera, times its alpha, and the alpha.
float4 shade(VertexOutput input, bool isFrontFace)
{
    let draw = pushConstants.draw;
    let lights = pushConstants.lights;
    let frame = draw.frame;
    let material = draw.materials[draw.material];
    let baseColor = baseColorAt(material, input.uv, frame->mipBias);
    let surface = surfaceAt(material, baseColor, input, isFrontFace, draw.flags, frame->mipBias);
    LitSurface lit;
    lit.position = worldPosition(frame, input.position.xy, input.position.z);
    lit.normal = surface.normal;
    lit.baseColor = surface.baseColor;
    lit.ambient = float3(lights.ambientLuminance);
    if (pushConstants.ambientLight != 0)
    {
        lit.ambient = ambientLuminance(pushConstants.ambientLights[pushConstants.ambientLight], surface.normal);
    }
    // Of the material's map alone: the ambient occlusion of the frame is that of the surface behind.
    lit.occlusion = surface.occlusion;
    lit.roughness = surface.roughness;
    lit.metallic = surface.metallic;
    let distance = frame->nearPlane / input.position.z;
    let list = clusterList(input.position.xy, frame->sceneSize, distance, lights.clusterMaxLights);
    let radiance =
        reflectedRadiance(lights, lit, frame->cameraPosition, list) + surface.emitted * draw.emissiveScale;
    let alpha = saturate(baseColor.a);
    return float4(min(radiance, kMaxHdr) * alpha, alpha);
}

[shader("fragment")]
float4 psMain(VertexOutput input, bool isFrontFace : SV_IsFrontFace) : SV_Target0
{
    return shade(input, isFrontFace);
}

struct ReactiveOutput
{
    float4 color : SV_Target0;
    // How much of the pixel the transparent surfaces cover, for the TAA, which does not know how they move
    // (shaders/taa.slang). Blended like the color: with a in red and in alpha, 1 - (1 - a1)(1 - a2)...
    float4 reactive : SV_Target1;
};

[shader("fragment")]
ReactiveOutput psMainReactive(VertexOutput input, bool isFrontFace : SV_IsFrontFace)
{
    ReactiveOutput output;
    output.color = shade(input, isFrontFace);
    output.reactive = float4(output.color.a, 0.0, 0.0, output.color.a);
    return output;
}
