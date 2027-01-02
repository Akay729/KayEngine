// SPDX-License-Identifier: MIT
// The fifth pass of FSR 3.1 (render::Fsr3Upscaler). For each pixel of the 3D image: whether it has just come into
// sight, whether what moves under it does so in another way, whether its light has changed, for how long the
// history has held it, and whether it is a detail thinner than a pixel, which gets a lock.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_prepare_reactivity.h"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    PrepareReactivity(int2(threadId.xy));
}
