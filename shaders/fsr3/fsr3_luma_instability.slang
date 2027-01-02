// SPDX-License-Identifier: MIT
// The sixth pass of FSR 3.1 (render::Fsr3Upscaler): where the luminance goes back to one it had in the last four
// frames, the jitter makes it flicker, and the history counts more.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_luma_instability.h"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    LumaInstability(int2(threadId.xy));
}
