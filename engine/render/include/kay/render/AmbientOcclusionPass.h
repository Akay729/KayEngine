// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"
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
// mixing surfaces at different depths. At half resolution both work on images a quarter as large, between two
// more passes: "AmbientOcclusionDepth" first copies, for each block of 2 x 2 pixels, the depth of the surface
// that covers most of it, which keeps the points the first pass looks at close in memory, and
// "AmbientOcclusionUpsample" last brings the result to the full resolution, following the edges. Details
// thinner than two pixels, such as the gap between two doors, keep only the occlusion of the surface around
// them. The pattern does not change with time: a still image stays still. It knows what the screen shows and
// nothing else: an object outside the image, or hidden behind another, occludes nothing, and the
// edges of the image are lighter than they should be. Created after the Device and destroyed before it.
class AmbientOcclusionPass
{
public:
    // The names of the passes in the graph, in the debug panel and in the statistics. The first is also the
    // switch of all of them (Renderer::declarePasses). The last two are there at half resolution only.
    static constexpr std::string_view kName = "AmbientOcclusion";
    static constexpr std::string_view kFilterName = "AmbientOcclusionFilter";
    static constexpr std::string_view kDepthName = "AmbientOcclusionDepth";
    static constexpr std::string_view kUpsampleName = "AmbientOcclusionUpsample";
    // The format of the first pass's image, which the filter reads: the ambient occlusion with the noise of
    // its pattern in red, the depth of its pixels in green.
    static constexpr rhi::Format kNoisyFormat = rhi::Format::Rg16Float;

    // Creates the pipelines; nullopt (logged) when one cannot be created.
    [[nodiscard]] static std::optional<AmbientOcclusionPass> create(rhi::Device& device,
                                                                    const AmbientOcclusionPassDesc& desc);
    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~AmbientOcclusionPass();
    AmbientOcclusionPass(AmbientOcclusionPass&& other) noexcept;
    AmbientOcclusionPass& operator=(AmbientOcclusionPass&& other) noexcept;
    AmbientOcclusionPass(const AmbientOcclusionPass&) = delete;
    AmbientOcclusionPass& operator=(const AmbientOcclusionPass&) = delete;

    // Adds the passes to `graph`, after the one that draws `targets`, and returns the filtered image: a new
    // temporary texture of the graph, as large as the targets, in kAmbientOcclusionFormat, for
    // LightingParams::ambientOcclusion. `frameConstants` is the address FrameConstantsBuffer::write returned
    // for the frame that draws the targets. Values of `settings` outside their ranges are brought back into
    // them. `extraUsage` is added to the usages of the image, for example CopySource to read it back. `graph`
    // must live until it has executed.
    [[nodiscard]] GraphTexture addPasses(RenderGraph& graph, const GBufferTargets& targets,
                                         u64 frameConstants, const AmbientOcclusionSettings& settings,
                                         rhi::TextureUsage extraUsage = rhi::TextureUsage::None) const;

    // The passes that come after the first one, on an image `noisy` that the caller made in kNoisyFormat, as
    // large as the first pass's (half of `size`, rounded up, with settings.halfResolution): for the tests of
    // the filter. `depth` and `normal` are the depth and the normals of the G-buffer, of one sample, `size`
    // pixels large. Returns what addPasses returns.
    [[nodiscard]] GraphTexture addFilterPasses(RenderGraph& graph, GraphTexture depth, GraphTexture normal,
                                               platform::Extent2D size, GraphTexture noisy,
                                               u64 frameConstants, const AmbientOcclusionSettings& settings,
                                               rhi::TextureUsage extraUsage = rhi::TextureUsage::None) const;

private:
    // The pipelines, one for each entry point of the shader and format of its image.
    struct Pipelines
    {
        rhi::PipelineHandle main; // psMain, the first pass
        rhi::PipelineHandle
            filter; // psFilter, into kAmbientOcclusionFormat: the last pass at full resolution
        rhi::PipelineHandle halfFilter; // psFilter at half resolution, into an image the upsampling reads
        rhi::PipelineHandle depth;      // psDepth
        rhi::PipelineHandle upsample;   // psUpsample
    };

    AmbientOcclusionPass(rhi::Device& device, const Pipelines& pipelines);
    void destroy();
    // The images of the pass "AmbientOcclusionDepth": the depth and the normal of the surface of each block
    // of 2 x 2 pixels of the G-buffer.
    struct HalfTargets
    {
        GraphTexture depth;
        GraphTexture normal;
    };

    // At half resolution: the pass "AmbientOcclusionDepth", and its images. `normalSamples` are those of
    // `normal`.
    [[nodiscard]] HalfTargets addDepthPass(RenderGraph& graph, GraphTexture depth, GraphTexture normal,
                                           u32 normalSamples, platform::Extent2D size,
                                           u64 frameConstants) const;
    // The filter, and at half resolution the upsampling, of `noisy`. `halfDepth` is addDepthPass's image, or
    // invalid at full resolution.
    [[nodiscard]] GraphTexture addFilterAndUpsample(RenderGraph& graph, GraphTexture depth,
                                                    GraphTexture halfDepth, platform::Extent2D size,
                                                    GraphTexture noisy, u64 frameConstants,
                                                    const AmbientOcclusionSettings& settings,
                                                    rhi::TextureUsage extraUsage) const;

    rhi::Device* m_device = nullptr;
    Pipelines m_pipelines;
};

} // namespace kay::render
