// SPDX-License-Identifier: MIT
// Exposure: how bright the frame shows the luminances of hdr, which are in cd/m² (ARCHITECTURE.md §4). The
// exposure value EV100 says it in the photographer's unit, at ISO 100: one more EV halves the image. The
// constants are those of Lagarde and de Rousiers ("Moving Frostbite to Physically Based Rendering", 2014).
// shaders/exposure.slang measures the image, shaders/tonemap.slang applies the result: both import this
// module, `import common.exposure;`. render::exposureFromEv100 and render::ev100FromLuminance are the same
// formulas in C++.
module exposure;

// The luminance of a linear color with the primaries of sRGB (ITU-R BT.709).
public float luminanceOf(float3 color)
{
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}

// The factor that brings luminances to the image, where 1 is white: the brightest luminance a camera records
// at `ev100` without clipping, 1.2 × 2^EV100 cd/m², becomes 1.
public float exposureFromEv100(float ev100)
{
    return exp2(-ev100) / 1.2;
}

// What the automatic exposure makes of the average of the image: the middle gray, 18% of white. The light meter
// of a camera aims at 10%, log2(8 L), and leaves a room with pale walls dark.
static const float kMiddleGray = 0.18;

// The EV100 at which an image of average luminance `average`, in cd/m², becomes the middle gray on average.
public float ev100FromLuminance(float average)
{
    return log2(average / (1.2 * kMiddleGray));
}

// The automatic exposure, kept on the GPU from frame to frame (render::ExposurePass). Scalar layout, 16
// bytes. Mirrored by ExposureState in engine/render/src/GpuTypes.h.
public struct ExposureState
{
    public float ev100;        // 0: in use, adapted over time
    public float meteredEv100; // 4: the one the image asks for, toward which ev100 moves
    public float exposure;     // 8: exposureFromEv100 of ev100: what multiplies the image
    public uint pixelCount;    // 12: the pixels the histogram counted
};
