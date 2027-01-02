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
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct SmaaPassDesc
{
    // SPIR-V of shaders/smaa.slang (bin/shaders/smaa.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
    // The formats of the images that addBlendPass draws into, *_SRGB ones, which encode the linear colors on
    // write. The second can be Undefined.
    std::array<rhi::Format, 2> outputFormats = {rhi::Format::Undefined, rhi::Format::Undefined};
    // Added to the usages of SmaaTargets, for example CopySource to read them back.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// What the first two passes of SMAA find, temporary textures of the graph as large as the image.
struct SmaaTargets
{
    GraphTexture
        edges; // 1 in red where a pixel differs from the one on its left, in green from the one above
    GraphTexture weights; // how much of a pixel its neighbors cover
};

// SMAA 1x: smooths the jagged edges of a finished image, looking only at its pixels (AntiAliasing::Smaa). It
// recognizes steps, corners and diagonals, so it blurs less than FxaaPass does, for some more work. Where
// there is no edge the image does not change. Three full-screen triangles, shaders/smaa.slang, which runs the
// reference of its authors. Created after the Device and destroyed before it.
class SmaaPass
{
public:
    // The names of the passes in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kEdgesName = "SmaaEdges";
    static constexpr std::string_view kWeightsName = "SmaaWeights";
    static constexpr std::string_view kName = "SMAA";

    // Creates the pipelines and the two small tables of the reference; nullopt (logged) when it cannot.
    [[nodiscard]] static std::optional<SmaaPass> create(rhi::Device& device, const SmaaPassDesc& desc);
    // Destroys them; the device lets them go once the GPU has finished with them.
    ~SmaaPass();
    SmaaPass(SmaaPass&& other) noexcept;
    SmaaPass& operator=(SmaaPass&& other) noexcept;
    SmaaPass(const SmaaPass&) = delete;
    SmaaPass& operator=(const SmaaPass&) = delete;

    // Adds to `graph` the passes that find the edges of `source`, of `size` pixels, an *_SRGB image that
    // TonemapPass has drawn with TonemapParams::storeLuma, and how much they cover. `graph` must live until
    // it has executed.
    [[nodiscard]] SmaaTargets addWeightPasses(RenderGraph& graph, GraphTexture source,
                                              platform::Extent2D size, const SmaaSettings& settings) const;
    // Adds the pass that draws the smoothed `source` over the whole of `output`, as large, whose format is
    // the one numbered `format` in SmaaPassDesc::outputFormats. `overlay` is laid over the result as
    // TonemapParams::overlay is; invalid for none. `name` is for a second use of the pass in the same frame.
    void addBlendPass(RenderGraph& graph, GraphTexture source, const SmaaTargets& targets,
                      platform::Extent2D size, GraphTexture output, u32 format = 0, GraphTexture overlay = {},
                      std::string_view name = kName) const;

private:
    explicit SmaaPass(rhi::Device& device) : m_device(&device) {}
    void destroy();

    rhi::Device* m_device = nullptr; // nullptr once moved from
    rhi::TextureUsage m_extraUsage = rhi::TextureUsage::None;
    rhi::PipelineHandle m_edgesPipeline;
    rhi::PipelineHandle m_weightsPipeline;
    std::array<rhi::PipelineHandle, 2> m_blendPipelines; // one for each output format
    rhi::TextureHandle m_areaTexture;                    // how much of a pixel an edge covers, by its shape
    rhi::TextureHandle m_searchTexture; // how far the end of an edge is from the last two texels read
};

} // namespace kay::render
