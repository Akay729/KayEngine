// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
#include "kay/render/ShadowPass.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

struct LightingPassDesc
{
    // SPIR-V of shaders/lighting.slang (bin/shaders/lighting.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
};

// What a frame of the pass needs besides the lights.
struct LightingParams
{
    // Luminance of the uniform ambient light, in cd/m², the same from every direction
    // (RenderSettings::ambientLuminance). 0: only the lights.
    f32 ambientLuminance = 0.0f;
    // How much of the ambient light reaches each pixel, as AmbientOcclusionPass returns it: as large as the
    // targets, 1 where nothing hides it. Invalid, the default: only the occlusion of the materials' maps
    // counts.
    GraphTexture ambientOcclusion;
    // The occluded surfaces get back the light that bounces among the surfaces around them, more the lighter
    // they are (AmbientOcclusionSettings::multipleBounces).
    bool multipleBounces = false;
    // The shadow map of the light that casts the shadow, as ShadowPass draws it. Empty, the default, or with
    // a light beyond the first kMaxLights: no light casts a shadow.
    std::optional<ShadowMap> shadow;
};

// The pass "Lighting": adds to hdr the light that the surfaces of the G-buffer reflect toward the camera,
// from the lights of the RenderView (point, spot and directional, KHR_lights_punctual) and from a uniform
// ambient light, with the BRDF of glTF 2.0 (shaders/common/brdf.slang). A full-screen triangle with additive
// blending over the emitted light the pass "GBuffer" left in hdr; where nothing was drawn, hdr keeps the
// background. The position of each pixel comes back from its depth through the inverse of the camera's view
// and projection (the constants of the frame). Two occlusions darken the ambient light, and only that: the
// one of the material's map, in the alpha of albedo, and the one AmbientOcclusionPass computes. The darker of
// the two counts, for the diffuse part as it is or with the bounces, for the specular part through the fit of
// Lagarde and de Rousiers (shaders/common/brdf.slang). The light that casts the shadow is dimmed where its
// shadow map (params.shadow) is nearer to it than the point, through rhi's shadow sampler and the filter of
// ShadowSettings; the point moves first along its normal by the normal offset, against acne. Created after
// the Device and destroyed before it.
class LightingPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Lighting";
    // The lights one frame can use: the first ones of the RenderView, in its order.
    static constexpr u32 kMaxLights = 32;

    // Creates the pipeline and the buffers of the lights; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<LightingPass> create(rhi::Device& device,
                                                            const LightingPassDesc& desc);
    // Destroys the pipeline and the buffers; the device lets them go once the GPU has finished with them.
    ~LightingPass();
    LightingPass(LightingPass&& other) noexcept;
    LightingPass& operator=(LightingPass&& other) noexcept;
    LightingPass(const LightingPass&) = delete;
    LightingPass& operator=(const LightingPass&) = delete;

    // Adds the pass to `graph`, after the one that draws `targets` and those that compute
    // params.ambientOcclusion: it reads their albedo, normal, material and depth and adds to their hdr the
    // light of `lights` and of the ambient light. `frameConstants` is the address FrameConstantsBuffer::write
    // returned for the frame that draws the targets. The lights go into a buffer of this frame now, so call
    // it once per frame, before executing the graph (the buffers rotate over rhi::kFramesInFlight frames);
    // `graph` must live until it has executed. Of more than kMaxLights lights only the first kMaxLights
    // count, with a warning in the log each time their number changes.
    void addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                 std::span<const RenderLight> lights, const LightingParams& params);

    // The lights the last addPass used: at most kMaxLights.
    [[nodiscard]] u32 lightCount() const;

private:
    struct Impl;
    explicit LightingPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
