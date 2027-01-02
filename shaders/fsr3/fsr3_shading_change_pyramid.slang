// SPDX-License-Identifier: MIT
// The third pass of FSR 3.1 (render::Fsr3Upscaler), with AMD's single pass downsampler: how much the luminance of
// each surface differs from that of the frame before, from half the size of the image down.

#include "callbacks.slang"

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
#include "fsr3upscaler/ffx_fsr3upscaler_shading_change_pyramid.h"

[shader("compute")]
[numthreads(256, 1, 1)]
void csMain(uint3 groupId : SV_GroupID, uint threadIndex : SV_GroupIndex)
{
    ComputeShadingChangePyramid(groupId, threadIndex);
}
