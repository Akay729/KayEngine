// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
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
    GraphTexture current;    // hdr of this frame, drawn with the jitter
    GraphTexture velocity;   // GBufferTargets::velocity
    GraphTexture depth;      // GBufferTargets::depth
    platform::Extent2D size; // the size of the three, that of the 3D image
    u64 frameConstants = 0;  // FrameConstantsBuffer::write of this frame
    // The exposure that brings the image to the screen, about that of the frame before: the colors are
    // blended with weights that depend on how bright they are there.
    f32 exposure = 1.0f;
    // Starts the history over: after a cut to another camera or another scene.
    bool resetHistory = false;
};

// The pass "TAA", the temporal antialiasing. The frame is drawn every time with the projection moved by a
// fraction of a pixel (jitterOffset), so successive frames see different points of each pixel: the pass
// blends hdr with the history, the image it wrote in the frame before, read where each pixel's surface was
// then (the velocity), after bringing the history within the colors around the pixel in this frame. What it
// writes is the image the frame shows and the history of the next frame. The history is two images that stay
// between frames, in kHistoryFormat and as large as the 3D image: one is read and the other written, and they
// swap at every frame. A full-screen triangle, shaders/taa.slang. Created after the Device and destroyed
// before it.
class TaaPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "TAA";
    // How much the current frame counts once the history is full: about the last ten frames make the image.
    static constexpr f32 kCurrentWeight = 0.1f;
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
    // writes: the antialiased image of the frame, in kHistoryFormat. The history starts over with a new size,
    // with `resetHistory` and after reset: that frame shows `current` as it is, and the next ones count it
    // less and less, down to kCurrentWeight. Returns an invalid texture (logged) when the images of the
    // history cannot be created. Call it once per frame; `graph` must live until it has executed.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const TaaParams& params);
    // Starts the history over at the next addPass: after frames without the pass, which leave it stale.
    void reset();
    // How many frames the image of the last addPass blends: 1 when the history has just started over, then
    // one more at every frame. For the tests and the panel.
    [[nodiscard]] u32 historyFrames() const;

private:
    TaaPass(rhi::Device& device, rhi::PipelineHandle pipeline, rhi::TextureUsage extraUsage);
    // Replaces the images of the history with two of `size` pixels; false (logged) when they cannot be made.
    [[nodiscard]] bool createHistory(platform::Extent2D size);
    void destroyHistory();
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
    rhi::TextureUsage m_extraUsage = rhi::TextureUsage::None;
    std::array<rhi::TextureHandle, 2> m_history{};
    platform::Extent2D m_size{0, 0};
    u32 m_read = 0;   // which image of m_history holds the history: the other one is written
    u32 m_frames = 0; // historyFrames; 0 until the next addPass starts the history over
};

} // namespace kay::render
