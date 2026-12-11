// SPDX-License-Identifier: MIT
// Shared math helpers. Import them with `import common.math;` (shaders/ is the import root).
module math;

// Pi in float precision.
public static const float kPi = 3.14159265358979323846;

// sRGB EOTF (IEC 61966-2-1): sRGB-encoded [0, 1] -> linear. This is the exact piecewise curve the GPU
// applies when it samples an *_SRGB texture, so shader-side conversions match the hardware; pow(c, 2.2) is
// visibly off near black.
public float3 srgbToLinear(float3 c)
{
    let linearSegment = c / 12.92;
    let curveSegment = pow((c + 0.055) / 1.055, 2.4);
    // select() picks per component; the unused segment may be undefined (pow of a negative base) and is
    // discarded.
    return select(c <= 0.04045, linearSegment, curveSegment);
}

// Exact inverse of srgbToLinear: linear [0, 1] -> sRGB-encoded, as the GPU does when writing an *_SRGB render
// target.
public float3 linearToSrgb(float3 c)
{
    let linearSegment = c * 12.92;
    let curveSegment = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, linearSegment, curveSegment);
}
