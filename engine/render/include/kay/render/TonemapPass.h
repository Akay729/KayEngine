// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct TonemapPassDesc
{
    // SPIR-V of shaders/tonemap.slang (bin/shaders/tonemap.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
    // The format of the images the pass draws into: an *_SRGB one, which encodes the linear colors on write.
    rhi::Format outputFormat = rhi::Format::Undefined;
};

// What one frame of the pass does. The defaults show an image as it is, up to 1.
struct TonemapParams
{
    // Multiplies the image before the curve: exposureFromEv100 of an exposure value, or 1 with the one below.
    f32 exposure = 1.0f;
    // The address that ExposurePass::addPass returned for this frame: the exposure the GPU worked out
    // multiplies the image too. 0 for none.
    u64 automaticExposure = 0;
    Tonemapper tonemapper = Tonemapper::None;
    // Noise of half a step of 8 bits (RenderSettings::dithering).
    bool dithering = false;
    // How much the image is sharpened before the exposure, from 0 (not at all) to TaaSettings::kMaxSharpness:
    // each color moves away from the average of its four neighbors, but not beyond the darkest and the
    // brightest of the five. For the image the TAA has blended.
    f32 sharpness = 0.0f;
    // The alpha of the output gets how bright each color looks (the root of its luminance) in place of 1: for
    // a filter that looks for the edges of the finished image, such as FxaaPass.
    bool storeLuma = false;
    // The image of the pass "DebugDraw" (DebugDrawPass::addPass), laid over the result as it is, after the
    // curve and the dithering, and stretched like `source`. Invalid for none.
    GraphTexture overlay;
};

// The pass "Tonemap": brings an image with linear colors of any brightness, such as hdr, onto the output of
// the frame. It multiplies the image by the exposure, applies the tonemapping curve, which brings the colors
// between 0 and 1, and dithers the result. An output larger than the image gets it stretched, with a bilinear
// filter; a smaller one gets the average of the texels under each of its pixels (supersampling, SSAA), which
// costs more the larger the image is: a box of 2 x 2 texels when it is exactly twice as large, and the filter
// of Mitchell and Netravali otherwise. Over the result it lays the lines of the debug drawing, if any. A
// full-screen triangle, shaders/tonemap.slang. Created after the Device and destroyed before it.
class TonemapPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Tonemap";

    // Creates the pipelines and a small buffer; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<TonemapPass> create(rhi::Device& device, const TonemapPassDesc& desc);
    // Destroys them; the device lets them go once the GPU has finished with them.
    ~TonemapPass();
    TonemapPass(TonemapPass&& other) noexcept;
    TonemapPass& operator=(TonemapPass&& other) noexcept;
    TonemapPass(const TonemapPass&) = delete;
    TonemapPass& operator=(const TonemapPass&) = delete;

    // Adds to `graph` the pass that draws `source`, of `sourceSize` pixels, over the whole of `output`, of
    // `outputSize` pixels, whose format is TonemapPassDesc::outputFormat. `name` is for a second use of the
    // pass in the same frame. `graph` must live until it has executed.
    void addPass(RenderGraph& graph, GraphTexture source, platform::Extent2D sourceSize, GraphTexture output,
                 platform::Extent2D outputSize, const TonemapParams& params,
                 std::string_view name = kName) const;

private:
    TonemapPass(rhi::Device& device, rhi::PipelineHandle pipeline, rhi::PipelineHandle reducePipeline,
                rhi::BufferHandle unitExposure);
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
    rhi::PipelineHandle m_reducePipeline; // for an image larger than the output
    // An exposure of 1, which the shader reads when there is no automatic one.
    rhi::BufferHandle m_unitExposure;
};

} // namespace kay::render
