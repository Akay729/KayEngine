// SPDX-License-Identifier: MIT
#pragma once

#include <optional>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"

namespace kay::render
{

// What one frame of an Upscaler reads.
struct UpscalerParams
{
    GraphTexture current;  // hdr of this frame, drawn with the jitter
    GraphTexture velocity; // GBufferTargets::velocity
    GraphTexture depth;    // GBufferTargets::depth
    // How much of each pixel the transparent surfaces cover, from 0 to 1 (TransparentPass::addPass): they
    // have no velocity, so the more they cover, the less the history counts. Invalid, the default: nowhere.
    GraphTexture reactive;
    platform::Extent2D size; // the size of them all, that of the 3D image
    // The size of the image the upscaler writes, and of its history: larger than `size` on both sides, or as
    // large. {0, 0}: `size`. Larger, the upscaler also brings the image to that size: over the frames the
    // jitter puts the pixels of the 3D image on all those of the output.
    platform::Extent2D outputSize;
    u64 frameConstants = 0; // FrameConstantsBuffer::write of this frame
    // How far the jitter moved the image of this frame, in pixels (jitterOffset): the upscaler rebuilds the
    // frame at the centers of the pixels. And after how many frames it comes back (jitterSampleCount).
    math::Vec2 jitter{0.0f};
    u32 jitterSampleCount = 8;
    // From the clip space of this frame, with the jitter, to that of the frame before, without it:
    // previousClipFromWorld * inverse(clipFromWorld). Where the velocity holds kVelocityFromDepth the
    // upscaler computes it with this matrix from the depth. nullopt when the camera has not moved: what
    // stands still has no velocity, and the upscaler computes nothing.
    std::optional<math::Mat4> previousClipFromClip;
    f32 nearPlane = 0.1f; // RenderCamera::nearPlane: a depth d is at the distance nearPlane / d
    // The tangents of half the angles that the camera sees, across and up: 1 / projection[0][0] and
    // 1 / projection[1][1].
    math::Vec2 tanHalfView{1.0f};
    f32 deltaSeconds = 0.0f; // RenderView::deltaSeconds
    // The exposure that brings the image to the screen, about that of the frame before: the colors are
    // blended with weights that depend on how bright they are there.
    f32 exposure = 1.0f;
    // Starts the history over: after a cut to another camera or another scene.
    bool resetHistory = false;
};

// Makes the image of the frame from that of the 3D scene and from the frames before (the history), at the
// size of the output or from fewer pixels: the temporal antialiasing (TaaPass) and FSR 3.1 (Fsr3Upscaler).
// The frame is drawn every time with the projection moved by a fraction of a pixel (jitterOffset), so
// successive frames see different points of each pixel, and the velocity says where each surface was.
// Renderer has one for each temporal AntiAliasing, and a frame uses one at most.
class Upscaler
{
public:
    virtual ~Upscaler() = default;

    // Adds the passes to `graph`, after the last one that draws into `params.current`, and returns the image
    // they write, of `params.outputSize`: linear colors, in a format with three channels at least. The
    // history starts over with a new size of the output, with `resetHistory` and after reset. Returns an
    // invalid texture (logged) when its images cannot be created. Call it once per frame; `graph` must live
    // until it has executed.
    [[nodiscard]] virtual GraphTexture addPass(RenderGraph& graph, const UpscalerParams& params) = 0;
    // Starts the history over at the next addPass: after frames without the upscaler, which leave it stale.
    virtual void reset() = 0;
    // How many frames the image of the last addPass blends: 1 when the history has just started over, then
    // one more at every frame. For the tests and the panel.
    [[nodiscard]] virtual u32 historyFrames() const = 0;

protected:
    Upscaler() = default;
    // Only the classes that derive from it are copied or moved, never an Upscaler by itself.
    Upscaler(const Upscaler&) = default;
    Upscaler& operator=(const Upscaler&) = default;
    Upscaler(Upscaler&&) noexcept = default;
    Upscaler& operator=(Upscaler&&) noexcept = default;
};

} // namespace kay::render
