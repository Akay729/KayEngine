// SPDX-License-Identifier: MIT
// The constants of the frame (render::FrameConstantsBuffer): the camera and the size of the 3D image, written
// once per frame into a buffer. The passes receive its address in their push constants and read it through
// the pointer: `import common.frame;`, then `pushConstants.frame->clipFromWorld`.
module frame;

// Scalar layout, 560 bytes: the offsets are in the comments. Mirrored by FrameConstants in
// engine/render/src/GpuTypes.h. The names say which space a matrix goes from and to: viewFromWorld takes a
// point from world space to the camera's (mul(viewFromWorld, p)).
public struct FrameConstants
{
    public float4x4 viewFromWorld; // 0: the camera's view; the camera looks along -Z
    public float4x4 clipFromView;  // 64: the projection: reversed Z, far plane at infinity
    public float4x4 clipFromWorld; // 128: clipFromView * viewFromWorld
    public float4x4 worldFromView; // 192: inverse of viewFromWorld
    public float4x4 viewFromClip;  // 256: inverse of clipFromView
    public float4x4 worldFromClip; // 320: inverse of clipFromWorld
    public float3 cameraPosition;  // 384: world space, meters
    public float nearPlane;        // 396: meters; a depth d is at the distance nearPlane / d from the camera
    public uint2 sceneSize;        // 400: the 3D image, as large as the G-buffer, in pixels
    public uint frameNumber;       // 408: counts the frames of the renderer from 0, and wraps around
    // 412: clipFromWorld without the jitter. The matrices above have it, as the depth the pass "GBuffer"
    // writes, so that a position rebuilt from the depth is the right one; the velocity and the debug drawing
    // use this one, so that a still image has no velocity and the lines stay still.
    public float4x4 unjitteredClipFromWorld;
    public float4x4 previousClipFromWorld; // 476: the frame before's, without the jitter
    public float2 jitter; // 540: how far the projection moves the image, in pixels (x right, y down)
    // 548: the size of the textures that hold the image: sceneSize, or more when the image changes size from
    // frame to frame (RenderSettings::dynamicResolution) and uses their top-left corner. To be used in place of
    // sceneSize only to turn texels into the coordinates of a texture; what is outside sceneSize is undefined.
    public uint2 textureSize;
    // 556: added to the mip level of the materials' textures. Below 0 when the TAA brings the image to a larger
    // output: it finds the detail of the output in them, over some frames.
    public float mipBias;
};

// The world-space point of the pixel whose center is `pixel` (SV_Position) at reversed-Z depth `depth`: the
// inverse of the camera's view and projection applied to the clip-space point. The viewport is flipped, so
// row 0 is the top of the image, +1 in normalized device coordinates.
public float3 worldPosition(FrameConstants* frame, float2 pixel, float depth)
{
    let uv = pixel / float2(frame->sceneSize);
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    let world = mul(frame->worldFromClip, clip);
    return world.xyz / world.w;
}
