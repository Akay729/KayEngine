// SPDX-License-Identifier: MIT
// The light of the probes of a level on an object that has no lightmap, as render::FrameGeometry gives it: one for
// the whole object, different for each side. `import common.probes;`.
module probes;

import common.lightmap;

// Scalar layout, 108 bytes. Mirrored by GpuAmbientLight in engine/render/src/GpuTypes.h.
public struct AmbientLight
{
    // math::SphericalHarmonics: the luminance, in cd/m², that the same light from all around would have for a
    // surface that faces each direction, as common/brdf.slang takes an ambient light.
    public float3 coefficients[9];
}

// The ambient light of a surface with the normal `normal`, in cd/m². Never 0, which in the G-buffer's target
// `indirect` is for where there is none; the harmonics can also go a little below it.
public float3 ambientLuminance(AmbientLight light, float3 normal)
{
    // math::harmonicsAt, with the same numbers.
    let n = normal;
    let c = light.coefficients;
    let luminance = c[0] * 0.282095 + (c[1] * n.y + c[2] * n.z + c[3] * n.x) * 0.488603 +
                    (c[4] * (n.x * n.y) + c[5] * (n.y * n.z) + c[7] * (n.z * n.x)) * 1.092548 +
                    c[6] * (0.315392 * (3.0 * n.z * n.z - 1.0)) + c[8] * (0.546274 * (n.x * n.x - n.y * n.y));
    return max(luminance, kMinIndirect);
}
