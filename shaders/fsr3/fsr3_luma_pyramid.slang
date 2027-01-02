// SPDX-License-Identifier: MIT
// The second pass of FSR 3.1 (render::Fsr3Upscaler), with AMD's single pass downsampler: the mean luminance of the
// image, in frameInfo, and the farthest distance at half the size.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_luma_pyramid.h"

[shader("compute")]
[numthreads(256, 1, 1)]
void csMain(uint3 groupId : SV_GroupID, uint threadIndex : SV_GroupIndex)
{
    ComputeAutoExposure(groupId, threadIndex);
}
