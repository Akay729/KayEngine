// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct TaaPassDesc
{
    // SPIR-V of shaders/taa.slang (bin/shaders/taa.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
    // Added to the usages of the two images of the history, for example CopySource to read them back in a
    // test.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// What one frame of the pass reads.
struct TaaParams
{
    GraphTexture current;  // hdr of this frame, drawn with the jitter
    GraphTexture velocity; // GBufferTargets::velocity
    GraphTexture depth;    // GBufferTargets::depth
    // How much of each pixel the transparent surfaces cover, from 0 to 1 (TransparentPass::addPass): they
    // have no velocity, so the more they cover, the less the history counts. Invalid, the default: nowhere.
    GraphTexture reactive;
    platform::Extent2D size; // the size of them all, that of the 3D image
    // The size of the image the pass writes, and of its history: larger than `size` on both sides, or as
    // large. {0, 0}: `size`. Larger, the pass also brings the image to that size: over the frames the jitter
    // puts the pixels of the 3D image on all those of the output.
    platform::Extent2D outputSize;
    u64 frameConstants = 0; // FrameConstantsBuffer::write of this frame
    // How far the jitter moved the image of this frame, in pixels (jitterOffset): the pass rebuilds the frame
    // at the centers of the pixels.
    math::Vec2 jitter{0.0f};
    // From the clip space of this frame, with the jitter, to that of the frame before, without it:
    // previousClipFromWorld * inverse(clipFromWorld). Where the velocity holds kVelocityFromDepth the pass
    // computes it with this matrix from the depth. nullopt when the camera has not moved: what stands still
    // has no velocity, and the pass computes nothing.
    std::optional<math::Mat4> previousClipFromClip;
    // The exposure that brings the image to the screen, about that of the frame before: the colors are
    // blended with weights that depend on how bright they are there.
    f32 exposure = 1.0f;
    // Starts the history over: after a cut to another camera or another scene.
    bool resetHistory = false;
};

// The filter that rebuilds a frame drawn with `jitter` (pixels, as jitterOffset) at the centers of the
// pixels: the neighbor at (x, y), each from -1 to 1, weighs x[x + 1] * y[y + 1], that is exp(-sharpness d^2),
// with d the distance in pixels between where the neighbor was drawn and the center; the nine weights add up
// to one. The same for every pixel of a frame, so the CPU computes them once.
struct TaaFilterWeights
{
    std::array<f32, 3> x{};
    std::array<f32, 3> y{};
};
[[nodiscard]] TaaFilterWeights taaFilterWeights(math::Vec2 jitter);

// The pass "TAA", the temporal antialiasing. The frame is drawn every time with the projection moved by a
// fraction of a pixel (jitterOffset), so successive frames see different points of each pixel: the pass
// blends hdr with the history, the image it wrote in the frame before, read where each pixel's surface was
// then (the velocity), after bringing the history within the colors around the pixel in this frame. What it
// writes is the image the frame shows and the history of the next frame. The history is two images that stay
// between frames, in kHistoryFormat and of TaaParams::outputSize, so it goes on when the 3D image changes
// size: one is read and the other written, and they swap at every frame; the alpha of the history holds the
// locks of the details thinner than a pixel, which keep them from flickering (shaders/taa.slang). A compute
// shader, with groups of kGroupSize x kGroupSize pixels. Created after the Device and destroyed before it.
class TaaPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "TAA";
    // How much the current frame counts once the history is full: about the last twenty frames make the
    // image. With 0.1 the eight points of the jitter left a ripple in the image of a still scene, which
    // flickered.
    static constexpr f32 kCurrentWeight = 0.05f;
    // The side of the groups of pixels of the shader (kGroupSize in shaders/taa.slang).
    static constexpr u32 kGroupSize = 8;
    // How narrow the filter of taaFilterWeights is. With the center alone, as before, every frame took a
    // different point of the pixel and the image of a still scene flickered with the jitter; a wider filter
    // flickers less but blurs (tests/render/TaaTests.cpp bounds the blur).
    static constexpr f32 kFilterSharpness = 8.0f;
    static constexpr rhi::Format kHistoryFormat = rhi::Format::Rgba16Float;

    // Creates the pipeline; nullopt (logged) when it cannot be created. The images of the history come with
    // the first addPass.
    [[nodiscard]] static std::optional<TaaPass> create(rhi::Device& device, const TaaPassDesc& desc);
    // Destroys the pipeline and the history; the device lets them go once the GPU has finished with them.
    ~TaaPass();
    TaaPass(TaaPass&& other) noexcept;
    TaaPass& operator=(TaaPass&& other) noexcept;
    TaaPass(const TaaPass&) = delete;
    TaaPass& operator=(const TaaPass&) = delete;

    // Adds the pass to `graph`, after the last one that draws into `params.current`, and returns the image it
    // writes: the antialiased image of the frame, in kHistoryFormat. The history starts over with a new size
    // of the output, with `resetHistory` and after reset: that frame shows `current` as it is, and the next
    // ones count it less and less, down to kCurrentWeight. Returns an invalid texture (logged) when the
    // images of the history cannot be created. Call it once per frame; `graph` must live until it has
    // executed.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const TaaParams& params);
    // Starts the history over at the next addPass: after frames without the pass, which leave it stale.
    void reset();
    // How many frames the image of the last addPass blends: 1 when the history has just started over, then
    // one more at every frame. For the tests and the panel.
    [[nodiscard]] u32 historyFrames() const;

private:
    TaaPass(rhi::Device& device, rhi::PipelineHandle pipeline, rhi::PipelineHandle upscalePipeline,
            rhi::TextureUsage extraUsage);
    // Replaces the images of the history with two of `size` pixels; false (logged) when they cannot be made.
    [[nodiscard]] bool createHistory(platform::Extent2D size);
    void destroyHistory();
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
    rhi::PipelineHandle m_upscalePipeline; // for an output larger than the 3D image
    rhi::TextureUsage m_extraUsage = rhi::TextureUsage::None;
    std::array<rhi::TextureHandle, 2> m_history{};
    platform::Extent2D m_size{0, 0};
    u32 m_read = 0;   // which image of m_history holds the history: the other one is written
    u32 m_frames = 0; // historyFrames; 0 until the next addPass starts the history over
};

} // namespace kay::render
