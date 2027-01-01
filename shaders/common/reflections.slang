// SPDX-License-Identifier: MIT
// The light that shiny surfaces reflect from the reflection probes of a level (render::GpuReflections): cubemaps
// that kay-bake has drawn ahead, each from a point of a room. `import common.reflections;`, then reflectedLight.
module reflections;

import common.bindless;
import common.exposure;

// Scalar layout, 88 bytes. Mirrored by GpuReflectionProbe in engine/render/src/GpuTypes.h.
public struct ReflectionProbe
{
    public float3 axisX; // 0: of the box, unit vectors in the world
    public float3 axisY; // 12
    public float3 axisZ; // 24
    public float3 center;   // 36: of the box, in the world, meters
    public float3 halfSize; // 48
    public float3 position; // 60: where the cubemap was drawn from, in the world
    public float fade;      // 72: meters outside the box over which it goes away
    public float inverseLuminance; // 76: 1 / the mean luminance of the cubemap, or 0
    public float lastLevel;        // 80: of the cubemap: the one for a roughness of 1
    public uint texture;           // 84: into gCubeTextures
};

// Nothing else of the probes changes a pixel by more than what is left here.
static const float kNothingLeft = 0.01;
// From this roughness to 1 the probes leave their place to the light around the surface.
static const float kLastMirror = 0.5;

// `v` along the axes of the box.
float3 toBox(ReflectionProbe probe, float3 v)
{
    return float3(dot(v, probe.axisX), dot(v, probe.axisY), dot(v, probe.axisZ));
}

// How much of `probe` there is at `point`, relative to its center and along its axes: 1 in the box, less outside.
float weightAt(ReflectionProbe probe, float3 point)
{
    return saturate(1.0 - length(max(abs(point) - probe.halfSize, 0.0)) / probe.fade);
}

// The cubemap of `probe` as who stands at `position` sees it toward `direction`. What it shows is taken to be on the
// sides of the box: the direction goes from there to the point of the side that it meets, seen from where the
// cubemap was drawn (the parallax correction of Lagarde and Zanuttini, 2012).
float3 probeRadiance(ReflectionProbe probe, float3 position, float3 direction, float roughness)
{
    let from = clamp(toBox(probe, position - probe.center), -probe.halfSize, probe.halfSize);
    let along = toBox(probe, direction);
    // The distance to the side ahead on each axis. Never 0 / 0: a direction that lies in a plane gets far away.
    let speed = max(abs(along), 1e-6);
    let sides = (probe.halfSize - from * sign(along)) / speed;
    let distance = min(sides.x, min(sides.y, sides.z));
    let inBox = from + along * distance;
    let met = probe.center + probe.axisX * inBox.x + probe.axisY * inBox.y + probe.axisZ * inBox.z;
    return gCubeTextures[NonUniformResourceIndex(probe.texture)]
        .SampleLevel(gSamplers[kSamplerLinearClamp], met - probe.position, roughness * probe.lastLevel)
        .rgb;
}

// What a surface with the perceptual `roughness` reflects toward `toCamera`, as a luminance in cd/m²: for the
// specular part of ambientRadiance. `ambient` is the luminance of what is around it, from its lightmap or else:
// where there is no probe it is all there is.
//
// The `count` probes come from the smallest to the largest, and each leaves to the next ones what it does not take.
// A point of a wall is also on the side of the box of the next room: what counts is where a point as far in front
// of it as the fade is.
//
// A probe is as bright as the place where it was drawn, not as the corner where the surface is. The rougher the
// surface, the more of the room it reflects at once, and the more `ambient` says how much light there is. With a
// roughness of 1 it reflects almost as a matte one does, half of what is around it: `ambient` is that light, and a
// probe only knows the one of another place, with the color of what is under the probe.
public float3 reflectedLight(ReflectionProbe* probes, uint count, float3 position, float3 normal, float3 toCamera,
                             float roughness, float3 ambient)
{
    // A rough lobe leans toward the normal (Lagarde and de Rousiers, "Moving Frostbite to PBR", 2014).
    let alpha = roughness * roughness;
    let mirrored = reflect(-toCamera, normal);
    let direction = lerp(normal, mirrored, (1.0 - alpha) * (sqrt(1.0 - alpha) + alpha));
    let byAmbient = smoothstep(0.0, 1.0, roughness);
    let brightness = luminanceOf(ambient);
    var left = 1.0 - smoothstep(kLastMirror, 1.0, roughness);
    var light = ambient * (1.0 - left);
    for (uint i = 0; i < count && left > kNothingLeft; ++i)
    {
        let probe = probes[i];
        let weight = weightAt(probe, toBox(probe, position + normal * probe.fade - probe.center));
        if (weight > 0.0)
        {
            let scale = lerp(1.0, brightness * probe.inverseLuminance, byAmbient);
            light += probeRadiance(probe, position, direction, roughness) * scale * weight * left;
            left *= 1.0 - weight;
        }
    }
    return light + ambient * left;
}
