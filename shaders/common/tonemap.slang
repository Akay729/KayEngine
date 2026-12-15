// SPDX-License-Identifier: MIT
// Tonemapping: from the exposed colors, linear and without an upper limit, to those the screen can show, linear
// from 0 to 1. Import it with `import common.tonemap;`. tests/render/TonemapTests.cpp checks every function
// against a C++ reference, on the GPU through tests/shaders/tonemap_test.slang.
module tonemap;

// Values of render::Tonemapper.
public static const uint kTonemapperPbrNeutral = 0;
public static const uint kTonemapperAces = 1;
public static const uint kTonemapperNone = 2;

// Khronos PBR Neutral (2024, https://github.com/KhronosGroup/ToneMapping): the colors of the materials stay
// what they are, and only the bright lights are compressed. From a color it first takes away the light that a
// dielectric reflects at normal incidence (4%, less in the darkest colors), so that a base color lit by
// a light of 1 comes out as it is. Then, where the largest channel is above 0.76, it compresses the rest of
// the range into what is left up to 1, and fades the color to white the more it compressed it.
public float3 tonemapPbrNeutral(float3 color)
{
    let kFresnel = 0.04;
    let kStartCompression = 0.8 - kFresnel;
    let kDesaturation = 0.15;
    let darkest = min(color.r, min(color.g, color.b));
    let offset = darkest < 2.0 * kFresnel ? darkest - darkest * darkest / (4.0 * kFresnel) : kFresnel;
    let shifted = color - offset;
    let peak = max(shifted.r, max(shifted.g, shifted.b));
    if (peak < kStartCompression)
    {
        return shifted;
    }
    let range = 1.0 - kStartCompression;
    let newPeak = 1.0 - range * range / (peak + range - kStartCompression);
    let toWhite = 1.0 - 1.0 / (kDesaturation * (peak - newPeak) + 1.0);
    return lerp(shifted * (newPeak / peak), float3(newPeak), toWhite);
}

// ACES, the fit of Stephen Hill of the reference rendering transform (RRT) and of the output transform (ODT)
// for sRGB screens, as published in MJP's BakingLab (MIT license): the look of film, with more contrast and
// bright colors that fade to white.
public float3 tonemapAces(float3 color)
{
    // sRGB to the primaries the curve works on, with the RRT's desaturation.
    let acesFromSrgb = float3x3(0.59719, 0.35458, 0.04823,  //
                                0.07600, 0.90834, 0.01566,  //
                                0.02840, 0.13383, 0.83777);
    // And back, with the ODT's desaturation.
    let srgbFromAces = float3x3(1.60475, -0.53108, -0.07367,  //
                                -0.10208, 1.10813, -0.00605,  //
                                -0.00327, -0.07276, 1.07602);
    let v = mul(acesFromSrgb, color);
    let fitted = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
    return saturate(mul(srgbFromAces, fitted));
}

// The curve `tonemapper` (kTonemapper*) applied to an exposed color, whose channels are not negative.
public float3 applyTonemapper(uint tonemapper, float3 color)
{
    switch (tonemapper)
    {
        case kTonemapperPbrNeutral:
            return tonemapPbrNeutral(color);
        case kTonemapperAces:
            return tonemapAces(color);
        default:
            return saturate(color); // none: what does not fit is cut at 1
    }
}

// Interleaved gradient noise (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare",
// 2014), between -0.5 and 0.5: each pixel its value, still over time, with those of every 3 × 3 pixels spread
// over the whole range.
public float ditherNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 0.5;
}

// The linear color that, encoded in sRGB on 8 bits, is `noise` steps away from `color`: dithering, which turns
// the bands of a dark gradient into a fine grain. The target encodes the color by itself (an *_SRGB format),
// so the step is brought back to linear light with the slope of the decoding curve (srgbToLinear). A color
// that already falls on one of the 256 steps stays on it.
public float3 ditherSrgb8(float3 color, float noise)
{
    let slope = max(float3(1.0 / 12.92), (2.4 / 1.055) * pow(color, float3(1.0 - 1.0 / 2.4)));
    return color + (noise / 255.0) * slope;
}
