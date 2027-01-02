// SPDX-License-Identifier: MIT
// The fourth pass of FSR 3.1 (render::Fsr3Upscaler): where the light has changed, from the pyramid of the pass
// before, at half the size. There the history counts less.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_shading_change.h"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    ShadingChange(int2(threadId.xy));
}
