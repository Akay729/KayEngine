// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/platform/Window.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

// The formats of the G-buffer (ARCHITECTURE.md §5; shaders/common/gbuffer.slang describes the contents).
inline constexpr rhi::Format kGBufferAlbedoFormat = rhi::Format::Rgba8Srgb; // base color; occlusion in alpha
inline constexpr rhi::Format kGBufferNormalFormat = rhi::Format::Rg16Snorm; // world-space normal, octahedral
inline constexpr rhi::Format kGBufferMaterialFormat =
    rhi::Format::Rgba8Unorm;                                               // roughness, metallic, model, free
inline constexpr rhi::Format kGBufferHdrFormat = rhi::Format::Rgba16Float; // emitted light, then all light
inline constexpr rhi::Format kGBufferDepthFormat = rhi::Format::D32Float;  // reversed Z
// How far each pixel has moved on the screen since the frame before, in texture coordinates: only for the TAA
// and the view "Velocity".
inline constexpr rhi::Format kGBufferVelocityFormat = rhi::Format::Rg16Float;
// The velocity, on both axes, of the pixels the pass "GBuffer" leaves to the TAA (GBufferPassParams::
// velocityOfMovingPartsOnly): four images to the left and up in one frame, which a surface that moved that
// far, with no history to read anyway, is the only one to share. Mirrored in shaders/taa.slang.
inline constexpr f32 kVelocityFromDepth = -4.0f;

// The format of GBufferTargets::indirect on `device`: 4 bytes a pixel (Rg11b10Float) where the GPU can draw
// into it, otherwise Rgba16Float.
[[nodiscard]] rhi::Format gbufferIndirectFormat(const rhi::Device& device);

// The textures of the G-buffer in a RenderGraph. With MSAA (samples > 1) albedo, normal, material, indirect
// and velocity have that many samples per pixel; the pass "GBuffer" draws the light and the depth into
// multisampledHdr and multisampledDepth, and resolves them into hdr and depth, which keep one sample.
struct GBufferTargets
{
    GraphTexture albedo;
    GraphTexture normal;
    GraphTexture material;
    // One sample: the light of each pixel, which the passes after "GBuffer" read and write. Without MSAA the
    // pass "GBuffer" writes the emitted light into it; with MSAA it gets the average of multisampledHdr,
    // unless the pass "Lighting" writes all of it (GBufferPassParams::resolveHdr).
    GraphTexture hdr;
    // One sample: reversed Z. With MSAA, sample 0 of multisampledDepth, for the passes that read the depth of
    // a pixel: ambient occlusion, debug drawing, views of the G-buffer.
    GraphTexture depth;
    // Invalid unless asked for: then the pass "GBuffer" writes the velocity too, with the pipelines that have
    // it. The surface at uv was at uv - velocity in the frame before; 0 where nothing is drawn, or
    // kVelocityFromDepth with GBufferPassParams::velocityOfMovingPartsOnly.
    GraphTexture velocity;
    // Invalid unless asked for, in the frames that show lightmaps: then the pass "GBuffer" writes the light
    // of the lightmap of each pixel, as the luminance, in cd/m², that the same light from all around would
    // have. The pass "Lighting" takes it in place of the uniform ambient light; 0 where there is no lightmap.
    GraphTexture indirect;
    // With MSAA only: the emitted light and the depth of every sample.
    GraphTexture multisampledHdr;
    GraphTexture multisampledDepth;
    platform::Extent2D size; // of every target, in pixels
    // Per pixel of albedo, normal, material, indirect, velocity and the multisampled targets.
    u32 samples = 1;
};

// Declares the G-buffer as temporary textures of `graph`, `size` pixels each, with the velocity target if
// `velocity`, and `samples` samples per pixel (1, or a count of msaaSampleCounts). `extraUsage` is added to
// every target of one sample, for example CopySource to read them back in a test. With `indirect`, the format
// of gbufferIndirectFormat, there is the target for the light of the lightmaps too. The textures have
// `reserved` pixels when that is more (TransientTextureDesc::reservedWidth), and so do those of the passes
// that draw into images as large as the G-buffer.
[[nodiscard]] GBufferTargets createGBufferTargets(RenderGraph& graph, platform::Extent2D size,
                                                  rhi::TextureUsage extraUsage = rhi::TextureUsage::None,
                                                  bool velocity = false, u32 samples = 1,
                                                  rhi::Format indirect = rhi::Format::Undefined,
                                                  platform::Extent2D reserved = {});

// The samples per pixel that every target of the G-buffer supports on `device`, as
// rhi::Device::supportedSampleCounts gives them: a mask in which each count is its own bit (1, 2, 4, 8).
// Always 1 and 4.
[[nodiscard]] u32 msaaSampleCounts(const rhi::Device& device);
// The count of more than one sample, among those in `supported` (a mask as msaaSampleCounts returns), nearest
// to `requested`: `requested` itself when it is there; between two equally near, the smaller; 1 when only 1
// is.
[[nodiscard]] u32 nearestSampleCount(u32 supported, u32 requested);
// The bytes of the pixels of the G-buffer of createGBufferTargets, with these arguments: what the targets
// occupy in video memory, without the GPU's padding.
[[nodiscard]] u64 gbufferBytes(platform::Extent2D size, bool velocity, u32 samples,
                               rhi::Format indirect = rhi::Format::Undefined);

struct GBufferPassDesc
{
    // SPIR-V of shaders/gbuffer.slang (bin/shaders/gbuffer.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
    // The same for shaders/gbuffer_lightmaps.slang (bin/shaders/gbuffer_lightmaps.spv), for the targets with
    // GBufferTargets::indirect. Empty for a program that has none.
    std::span<const std::byte> lightmapShader;
    std::filesystem::path lightmapShaderPath;
};

// What a frame of the pass needs besides what it draws.
struct GBufferPassParams
{
    // Where nothing is drawn: hdr is cleared to this linear color. Where something is, hdr gets the light the
    // surface emits, to which the pass "Lighting" adds the light it reflects (LightingPass).
    std::array<f32, 4> background = {0.0f, 0.0f, 0.0f, 1.0f};
    // Multiplies the light that the materials emit (RenderSettings::emissiveScale).
    f32 emissiveScale = 1.0f;
    // The parts that cannot be seen through this frustum are not drawn (FrameGeometry::partsInside): the one
    // of the camera in the frame constants. Without it, every part is.
    std::optional<math::Frustum> frustum;
    // From where the levels of detail of the parts are chosen. Without it, the parts have all their
    // triangles.
    std::optional<DetailView> detail;
    // With the target `indirect`: the lightmaps that the geometry has been updated with.
    const GpuLightmaps* lightmaps = nullptr;
    // With the velocity target: only the parts that move (FramePart::moving) write it. The others, and where
    // nothing is drawn, keep kVelocityFromDepth, and the pass "TAA" computes their velocity from the depth
    // and the camera of the two frames. It spares the target and the vertices' second position for all that
    // stands still. False: every part writes it, for the view Velocity.
    bool velocityOfMovingPartsOnly = false;
    // False: the pass only clears its targets (RenderSettings turns it off this way).
    bool drawInstances = true;
    // With MSAA: the pass resolves multisampledHdr into hdr. False when the pass "Lighting" writes all of hdr
    // from multisampledHdr, which spares the resolve.
    bool resolveHdr = true;
};

// The pass "GBuffer": draws the parts of a FrameGeometry that the camera can see, with the meshes and
// materials of GpuAssets, into the G-buffer. One draw for each part, with the pipeline of its variant
// (PartVariant), all from shaders/gbuffer.slang. Created after the Device and destroyed before it.
class GBufferPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "GBuffer";

    // Creates the pipelines for targets of one sample; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<GBufferPass> create(rhi::Device& device, const GBufferPassDesc& desc);
    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~GBufferPass();
    GBufferPass(GBufferPass&& other) noexcept;
    GBufferPass& operator=(GBufferPass&& other) noexcept;
    GBufferPass(const GBufferPass&) = delete;
    GBufferPass& operator=(const GBufferPass&) = delete;

    // Creates the pipelines for targets of `samples` samples, with the target `indirect` if `lightmaps`, when
    // they do not exist yet: addPass needs them for anything but one sample without lightmaps. False (logged)
    // when they cannot be created.
    [[nodiscard]] bool preparePipelines(u32 samples, bool lightmaps = false);

    // Adds the pass to `graph`: it clears the targets (hdr to params.background, depth to the far plane) and
    // draws the parts of `geometry`, updated for this frame with the same `assets`, seen by the camera of
    // `frameConstants`: the address FrameConstantsBuffer::write returned for this frame. `geometry` and
    // `assets` must live, unchanged, until the graph has executed, and so must params.lightmaps. Call it once
    // per frame, after preparePipelines(targets.samples, targets.indirect.isValid()).
    void addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                 const FrameGeometry& geometry, const GpuAssets& assets, const GBufferPassParams& params);

    // About the last addPass: the draw calls, and the parts left out because params.frustum does not see
    // them. Both 0 when the pass only clears.
    [[nodiscard]] u32 drawCount() const;
    [[nodiscard]] u32 culledCount() const;
    [[nodiscard]] u64 triangleCount() const;
    // The bytes of system memory that the pass holds: its SPIR-V, and the list of the parts to draw.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    explicit GBufferPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
