// SPDX-License-Identifier: MIT
// The constants of the frame as the shaders see them (tests/render/RendererTests.cpp): csMain reads every
// field of FrameConstants (shaders/common/frame.slang) and writes it into an array of 4-byte values, in the
// order of the fields. A matrix goes row by row: element (row, column) is the one that mul(M, v) multiplies
// by v[column] into result[row].

import common.frame;

struct PushConstants
{
    FrameConstants* frame; // FrameConstantsBuffer::write
    // 137 values: six matrices, the camera's position, the near plane, the two sides of the image, the frame
    // number, the matrices without the jitter and of the frame before, and the jitter.
    uint* values;
};

[[vk::push_constant]]
PushConstants pushConstants;

void writeMatrix(inout uint index, float4x4 matrix)
{
    for (uint row = 0; row < 4; ++row)
    {
        for (uint column = 0; column < 4; ++column)
        {
            pushConstants.values[index] = asuint(matrix[row][column]);
            ++index;
        }
    }
}

void writeValue(inout uint index, uint value)
{
    pushConstants.values[index] = value;
    ++index;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csMain()
{
    let frame = pushConstants.frame;
    uint index = 0;
    writeMatrix(index, frame->viewFromWorld);
    writeMatrix(index, frame->clipFromView);
    writeMatrix(index, frame->clipFromWorld);
    writeMatrix(index, frame->worldFromView);
    writeMatrix(index, frame->viewFromClip);
    writeMatrix(index, frame->worldFromClip);
    writeValue(index, asuint(frame->cameraPosition.x));
    writeValue(index, asuint(frame->cameraPosition.y));
    writeValue(index, asuint(frame->cameraPosition.z));
    writeValue(index, asuint(frame->nearPlane));
    writeValue(index, frame->sceneSize.x);
    writeValue(index, frame->sceneSize.y);
    writeValue(index, frame->frameNumber);
    writeMatrix(index, frame->unjitteredClipFromWorld);
    writeMatrix(index, frame->previousClipFromWorld);
    writeValue(index, asuint(frame->jitter.x));
    writeValue(index, asuint(frame->jitter.y));
}
