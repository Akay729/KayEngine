// SPDX-License-Identifier: MIT
// The first pass of FSR 3.1 (render::Fsr3Upscaler). Of the nearest surface in the 3 x 3 pixels around each: its
// velocity, its depth, and where it was in the frame before (reconstructedDepth, which says later what has just
// come into sight); of the farthest one, its distance; and the luminance of the pixel.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_prepare_inputs.h"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    PrepareInputs(int2(threadId.xy));
}
