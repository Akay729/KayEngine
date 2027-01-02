// SPDX-License-Identifier: MIT
// Before the passes of FSR 3.1 (render::Fsr3Upscaler): zero where they write only some of the pixels, and read all.
// csMain the depths of the frame before, as large as the 3D image (0 is the far plane of the reversed Z), and the
// counter of the downsampler; csLocks the new locks, as large as the output.

#include "callbacks.slang"

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 threadId : SV_DispatchThreadID)
{
    if (isInImage(threadId.xy))
    {
        gStorageR32ui[pushConstants.reconstructedDepth][threadId.xy] = 0;
    }
    if (all(threadId == 0))
    {
        SPD_ResetAtomicCounter();
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csLocks(uint3 threadId : SV_DispatchThreadID)
{
    StoreNewLocks(threadId.xy, 0.0);
}
