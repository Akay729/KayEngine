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
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct FxaaPassDesc
{
    // SPIR-V of shaders/fxaa.slang (bin/shaders/fxaa.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
    // The format of the images the pass draws into: an *_SRGB one, which encodes the linear colors on write.
    rhi::Format outputFormat = rhi::Format::Undefined;
};

// The pass "FXAA": smooths the jagged edges of a finished image, looking only at its pixels
// (AntiAliasing::Fxaa). Where there is no edge the image does not change. A full-screen triangle,
// shaders/fxaa.slang, which says how it works. Created after the Device and destroyed before it.
class FxaaPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "FXAA";

    // Creates the pipeline; nullopt (logged) when it cannot be created.
    [[nodiscard]] static std::optional<FxaaPass> create(rhi::Device& device, const FxaaPassDesc& desc);
    // Destroys it; the device lets it go once the GPU has finished with it.
    ~FxaaPass();
    FxaaPass(FxaaPass&& other) noexcept;
    FxaaPass& operator=(FxaaPass&& other) noexcept;
    FxaaPass(const FxaaPass&) = delete;
    FxaaPass& operator=(const FxaaPass&) = delete;

    // Adds to `graph` the pass that draws `source`, of `size` pixels, over the whole of `output`, as large.
    // `source` is an *_SRGB image that TonemapPass has drawn with TonemapParams::storeLuma. `overlay` is laid
    // over the result as TonemapParams::overlay is; invalid for none. `name` is for a second use of the pass
    // in the same frame. `graph` must live until it has executed.
    void addPass(RenderGraph& graph, GraphTexture source, platform::Extent2D size, GraphTexture output,
                 const FxaaSettings& settings, GraphTexture overlay = {},
                 std::string_view name = kName) const;

private:
    FxaaPass(rhi::Device& device, rhi::PipelineHandle pipeline) : m_device(&device), m_pipeline(pipeline) {}
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
};

} // namespace kay::render
