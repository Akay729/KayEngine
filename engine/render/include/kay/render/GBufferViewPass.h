// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

struct GBufferViewPassDesc
{
    // SPIR-V of shaders/gbuffer_view.slang (bin/shaders/gbuffer_view.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
};

// What one frame of the pass shows.
struct GBufferViewParams
{
    // The target to show; not GBufferView::Final, which needs no pass: the program shows hdr. Nor
    // GBufferView::LightmapUv, which LightmapViewPass draws.
    GBufferView view = GBufferView::Albedo;
    // Distance shown white by GBufferView::Depth, in meters (RenderSettings::depthViewRange).
    f32 depthRange = 20.0f;
    // The image GBufferView::AmbientOcclusion shows, as AmbientOcclusionPass returns it. Invalid, the
    // default, when the frame does not compute it: the view is then white, nothing being occluded.
    GraphTexture ambientOcclusion;
    // The shadow map GBufferView::ShadowMap shows, as ShadowPass returns it. Invalid, the default, when no
    // light casts a shadow: the view is then white.
    GraphTexture shadowMap;
    // The lists whose lights GBufferView::LightCount counts, as LightClustersPass returns them. Empty, the
    // default, when the frame does not make them.
    std::optional<LightClusters> clusters;
    // The lights that every pixel computes besides those of its cluster: the directional ones or, without the
    // clusters, all of them.
    u32 lightCount = 0;
    // Added to the usages of the image the pass draws, for example CopySource to read it back.
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
};

// The pass "GBufferView": draws one target of the G-buffer, or the ambient occlusion computed from it, as an
// image to look at, so that what the passes before "Lighting" wrote can be checked on screen
// (RenderSettings::gbufferView, chosen in the debug panel). The image has the size of the G-buffer and the
// format of hdr, whose place it takes: the program shows it instead of the final image. Colors and values
// come out as they are stored: an albedo, a roughness of 0.5 as middle gray, a normal with x, y and z from -1
// to 1 as red, green and blue from 0 to 1, the distance in gray up to the depth range. Where nothing was
// drawn every view but the depth is black. GBufferView::Lightmap is the exception: a light in cd/m², for the
// program to show with an exposure and a tonemapping. Created after the Device and destroyed before it.
class GBufferViewPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "GBufferView";

    // Creates the pipeline; nullopt (logged) when it cannot be created.
    [[nodiscard]] static std::optional<GBufferViewPass> create(rhi::Device& device,
                                                               const GBufferViewPassDesc& desc);
    // Destroys the pipeline; the device lets it go once the GPU has finished with it.
    ~GBufferViewPass();
    GBufferViewPass(GBufferViewPass&& other) noexcept;
    GBufferViewPass& operator=(GBufferViewPass&& other) noexcept;
    GBufferViewPass(const GBufferViewPass&) = delete;
    GBufferViewPass& operator=(const GBufferViewPass&) = delete;

    // Adds the pass to `graph`, after the one that draws `targets`, and returns the image it draws: a new
    // temporary texture of the graph, as large as the targets, in kGBufferHdrFormat. `frameConstants` is the
    // address FrameConstantsBuffer::write returned for the frame that draws the targets: the depth is turned
    // back into a distance with the near plane of its camera. `graph` must live until it has executed.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                                       const GBufferViewParams& params) const;

private:
    GBufferViewPass(rhi::Device& device, rhi::PipelineHandle pipeline);

    rhi::Device* m_device = nullptr;
    rhi::PipelineHandle m_pipeline;
};

} // namespace kay::render
