// SPDX-License-Identifier: MIT
// The seventh and last pass of FSR 3.1 (render::Fsr3Upscaler), one thread for each pixel of the output: the pixels
// of the 3D image around it, weighed with a Lanczos filter by how near they fell, blended with the history after
// bringing that within the colors around. What it writes is the image of the frame and the next history.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_sample.h"
#include "fsr3upscaler/ffx_fsr3upscaler_upsample.h"
#include "fsr3upscaler/ffx_fsr3upscaler_reproject.h"
#include "fsr3upscaler/ffx_fsr3upscaler_accumulate.h"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    Accumulate(int2(threadId.xy));
}
