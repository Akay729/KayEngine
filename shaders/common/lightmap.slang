// SPDX-License-Identifier: MIT
// The lightmaps as the shaders read them: where each object has its own, in the table that render::GpuLightmaps
// fills, and the light that one gives to a point of a surface. `import common.lightmap;`.
module lightmap;

import common.bindless;
import common.math;

// Scalar layout, 24 bytes: the offsets are in the comments. Mirrored by GpuLightmapPlace in
// engine/render/src/GpuTypes.h. Place 0 of the table has no textures: it is for what has no lightmap.
public struct LightmapPlace
{
    public float2 scale;   // 0: from the uvs of the mesh's layout, from 0 to 1, to those of the page
    public float2 offset;  // 8
    public uint light;     // 16: Device::textureIndex of the page, in lux (assets::LightmapPage), or kNoTexture
    public uint direction; // 20: of where that light comes from
};

// The darkest light that the G-buffer's target `indirect` holds where there is a lightmap, in cd/m²: a tenth of
// what a night without a moon leaves on a surface. 0 is for where there is none.
public static const float kMinIndirect = 1e-4;

// How much more light than on the smooth surface a normal map can find, where the light grazes it.
static const float kMaxDetail = 4.0;

// How long the mean direction of a light is when it comes the same from all around a surface: each part of it
// counts as much as it lights, the cosine from the normal.
static const float kUniformDirectionLength = 2.0 / 3.0;

// The light on a surface, up to a factor, from the cosine between its normal and the mean direction of the light.
// `directional` is 1 for a light that comes all from there, and the surface gets its cosine; 0 for one that comes
// from a whole half of space around it, which goes out of sight a little at a time.
float lightAt(float cosine, float directional)
{
    return lerp(0.5 + 0.5 * cosine, max(cosine, 0.0), directional);
}

// What the light of a lightmap becomes on a surface with the normal `normal`, when it has been computed for
// `smoothNormal`: a factor. `direction` is the mean direction of the light, as long as the light is gathered
// around it (assets::LightmapPage::direction). Exact for a single lamp, and for a light that is the same from
// half of the space. Shorter than for that one, the light comes from more sides, and the normal counts less: not
// at all for a length of 0.
public float lightmapDetail(float3 direction, float3 normal, float3 smoothNormal)
{
    let length = length(direction);
    let toLight = direction / max(length, kUniformDirectionLength);
    let directional = saturate((length - kUniformDirectionLength) / (1.0 - kUniformDirectionLength));
    let detailed = lightAt(dot(normal, toLight), directional);
    let smooth = lightAt(dot(smoothNormal, toLight), directional);
    return clamp(detailed / max(smooth, 1e-3), 0.0, kMaxDetail);
}

// The light that the lightmap at `place` gives to a surface at `uv` of its page, as the luminance that the same
// light from all around would have, in cd/m²: what common/brdf.slang takes as an ambient light. `hasDetail` when
// `normal` comes from a normal map, and is not `smoothNormal`. Both on the front side of the surface, the one that
// the lightmap is of.
public float3 lightmapLuminance(LightmapPlace place, float2 uv, float3 normal, float3 smoothNormal, bool hasDetail)
{
    var illuminance = gTextures[place.light].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0).rgb;
    if (hasDetail)
    {
        let stored = gTextures[place.direction].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0).xyz;
        illuminance *= lightmapDetail(stored * 2.0 - 1.0, normal, smoothNormal);
    }
    return max(illuminance * (1.0 / kPi), kMinIndirect);
}
