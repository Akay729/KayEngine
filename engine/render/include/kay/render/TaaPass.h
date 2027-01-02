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
#include "kay/render/Upscaler.h"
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
// between frames, in kHistoryFormat and of UpscalerParams::outputSize, so it goes on when the 3D image
// changes size: one is read and the other written, and they swap at every frame; the alpha of the history
// holds the locks of the details thinner than a pixel, which keep them from flickering (shaders/taa.slang). A
// compute shader, with groups of kGroupSize x kGroupSize pixels. Created after the Device and destroyed
// before it.
class TaaPass final : public Upscaler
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
    ~TaaPass() override;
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
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const UpscalerParams& params) override;
    // Starts the history over at the next addPass: after frames without the pass, which leave it stale.
    void reset() override;
    // How many frames the image of the last addPass blends: 1 when the history has just started over, then
    // one more at every frame. For the tests and the panel.
    [[nodiscard]] u32 historyFrames() const override;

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
