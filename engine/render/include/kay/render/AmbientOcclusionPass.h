// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

// The format of the ambient occlusion: 1 where nothing hides the ambient light, 0 where everything does.
inline constexpr rhi::Format kAmbientOcclusionFormat = rhi::Format::R8Unorm;

struct AmbientOcclusionPassDesc
{
    // SPIR-V of shaders/ambient_occlusion.slang (bin/shaders/ambient_occlusion.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// The ambient occlusion of the frame: how much of the light that arrives from everywhere reaches each pixel,
// given the surfaces around it. GTAO (Jimenez and others, 2016) from the depth and the normals of the
// G-buffer, in two passes: "AmbientOcclusion" computes it from a few directions for each pixel, with a
// pattern that changes from pixel to pixel, and "AmbientOcclusionFilter" averages the pattern away without
// mixing surfaces at different depths. The pattern does not change with time: a still image stays still.
// It knows what the screen shows and nothing else: an object outside the image, or hidden behind another,
// occludes nothing, and the edges of the image are lighter than they should be. Created after the Device and
// destroyed before it.
class AmbientOcclusionPass
{
public:
    // The names of the two passes in the graph, in the debug panel and in the statistics. The first is also
    // the switch of both (Renderer::declarePasses).
    static constexpr std::string_view kName = "AmbientOcclusion";
    static constexpr std::string_view kFilterName = "AmbientOcclusionFilter";

    // Creates the two pipelines; nullopt (logged) when one cannot be created.
    [[nodiscard]] static std::optional<AmbientOcclusionPass> create(rhi::Device& device,
                                                                    const AmbientOcclusionPassDesc& desc);
    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~AmbientOcclusionPass();
    AmbientOcclusionPass(AmbientOcclusionPass&& other) noexcept;
    AmbientOcclusionPass& operator=(AmbientOcclusionPass&& other) noexcept;
    AmbientOcclusionPass(const AmbientOcclusionPass&) = delete;
    AmbientOcclusionPass& operator=(const AmbientOcclusionPass&) = delete;

    // Adds the two passes to `graph`, after the one that draws `targets`, and returns the filtered image: a
    // new temporary texture of the graph, as large as the targets, in kAmbientOcclusionFormat, for
    // LightingParams::ambientOcclusion. `frameConstants` is the address FrameConstantsBuffer::write returned
    // for the frame that draws the targets. Values of `settings` outside their ranges are brought back into
    // them. `extraUsage` is added to the usages of the image, for example CopySource to read it back. `graph`
    // must live until it has executed.
    [[nodiscard]] GraphTexture addPasses(RenderGraph& graph, const GBufferTargets& targets,
                                         u64 frameConstants, const AmbientOcclusionSettings& settings,
                                         rhi::TextureUsage extraUsage = rhi::TextureUsage::None) const;

private:
    AmbientOcclusionPass(rhi::Device& device, rhi::PipelineHandle pipeline,
                         rhi::PipelineHandle filterPipeline);
    void destroy();

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
    rhi::PipelineHandle m_filterPipeline;
};

} // namespace kay::render
