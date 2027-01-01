// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
#include "kay/render/ShadowPass.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

class GpuReflections;

struct LightingPassDesc
{
    // SPIR-V of shaders/lighting.slang (bin/shaders/lighting.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // SPIR-V of shaders/lighting_vertex.slang (bin/shaders/lighting_vertex.spv). Copied, like `shader`.
    std::span<const std::byte> vertexShader;
    // The files they came from, both or neither, so that Device::reloadShaders rebuilds the pipelines when
    // they change (F5).
    std::filesystem::path shaderPath;
    std::filesystem::path vertexShaderPath;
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
    // The lists of LightClustersPass, for the same lights: each pixel computes the lights of its cluster and
    // the directional ones. Empty, the default: every pixel computes all the lights.
    std::optional<LightClusters> clusters;
    // The reflection probes of the level, and the camera of the frame (projection * view, then where it is),
    // to choose those that it can see. nullptr, the default: the surfaces reflect the ambient light alone.
    const GpuReflections* reflections = nullptr;
    math::Mat4 clipFromWorld{1.0f};
    math::Vec3 cameraPosition{0.0f};
    // With MSAA: the exposure that brought the frame before to the screen, which says how bright a sample
    // will look, for the weights with which the samples of an edge are averaged.
    f32 exposure = 1.0f;
    // With MSAA: every sample of every pixel is computed (MsaaSettings::everySample).
    bool everySample = false;
};

// The lights of a frame, as LightingPass has put them on the GPU: for a pass that lights other surfaces with
// them (TransparentPass). The addresses are those of Device::bufferAddress, and last as long as the frame.
struct FrameLights
{
    u64 lights = 0;
    u64 data =
        0; // what else the shaders need: the shadow map, the table of DfgTable.h, the reflection probes
    u64 directionalLights = 0;
    u32 lightCount = 0;
    u32 directionalCount = 0;
    f32 ambientLuminance = 0.0f; // LightingParams::ambientLuminance
    bool multipleBounces = false;
    std::optional<LightClusters> clusters;
    std::optional<u32> shadowLight; // the light that casts the shadow, into the lights
    GraphTexture shadowMap; // valid with a shadowLight: the pass that uses these lights declares it reads it
    bool lit = true;        // false: the surfaces reflect nothing at all (LightingPass::noLights)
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
// ShadowSettings; the point moves first along its normal by the normal offset, against acne. With the lists
// of LightClustersPass (params.clusters) a pixel computes only the lights that reach its cluster.
//
// Where the surface has a lightmap (GBufferTargets::indirect), its light takes the place of the uniform
// ambient one, for both parts: the surroundings of the point are as bright as the light that reaches it. The
// same occlusions darken it.
//
// Near a reflection probe (params.reflections) the specular part comes from its cubemap instead, as the room
// is seen from there, and the rougher the surface is, the more that image is made as bright as the ambient
// light of the point (shaders/common/reflections.slang).
//
// With a multisampled G-buffer (GBufferTargets::samples > 1) two passes write all of hdr, without blending,
// with the emitted light of multisampledHdr: "Lighting" computes every pixel from its sample 0 and marks, in
// a depth target of one sample, the pixels whose samples may hold different surfaces
// (shaders/common/msaa.slang); "LightingEdges" draws over those, and only those thanks to the depth test, the
// average of all their samples, weighted with the inverse of their brightness on the screen
// (params.exposure). The pass "GBuffer" then does not need to resolve the emitted light into hdr
// (GBufferPassParams::resolveHdr). Created after the Device and destroyed before it.
class LightingPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Lighting";
    // With MSAA: the name of the second pass, which computes the pixels on the edges sample by sample. The
    // switch of kName turns it off too.
    static constexpr std::string_view kEdgesName = "LightingEdges";
    // The lights one frame can use: the first ones of the RenderView, in its order.
    static constexpr u32 kMaxLights = 1024;

    // Creates the pipelines and the buffers of the lights; nullopt (logged) when they cannot be created.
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
    // light of `lights` and of the ambient light; with MSAA it adds two passes, which read multisampledDepth
    // and multisampledHdr too and write all of hdr. `frameConstants` is the address
    // FrameConstantsBuffer::write returned for the frame that draws the targets. The lights go into a buffer
    // of this frame now, so call it once per frame, before executing the graph (the buffers rotate over
    // rhi::kFramesInFlight frames); `graph` must live until it has executed. Of more than kMaxLights lights
    // only the first kMaxLights count, with a warning in the log each time their number changes. Returns the
    // lights, for the passes after this one in the same frame.
    FrameLights addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                        std::span<const RenderLight> lights, const LightingParams& params);
    // For a frame without this pass: nothing reflects any light.
    [[nodiscard]] FrameLights noLights() const;

    // The lights the last addPass used: at most kMaxLights.
    [[nodiscard]] u32 lightCount() const;
    // The reflection probes it used: at most GpuReflections::kMaxVisible.
    [[nodiscard]] u32 reflectionCount() const;

private:
    struct Impl;
    explicit LightingPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
