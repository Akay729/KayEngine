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
#include "kay/platform/Window.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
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

// The textures of the G-buffer in a RenderGraph.
struct GBufferTargets
{
    GraphTexture albedo;
    GraphTexture normal;
    GraphTexture material;
    GraphTexture hdr;
    GraphTexture depth;
    platform::Extent2D size; // of every target, in pixels
};

// Declares the G-buffer as temporary textures of `graph`, `size` pixels each. `extraUsage` is added to every
// one, for example CopySource to read them back in a test.
[[nodiscard]] GBufferTargets createGBufferTargets(RenderGraph& graph, platform::Extent2D size,
                                                  rhi::TextureUsage extraUsage = rhi::TextureUsage::None);

struct GBufferPassDesc
{
    // SPIR-V of shaders/gbuffer.slang (bin/shaders/gbuffer.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// What a frame of the pass needs besides the view.
struct GBufferPassParams
{
    // Where nothing is drawn: hdr is cleared to this linear color. Where something is, hdr gets the light the
    // surface emits, to which the pass "Lighting" adds the light it reflects (LightingPass).
    std::array<f32, 4> background = {0.0f, 0.0f, 0.0f, 1.0f};
    // Multiplies the light that the materials emit (RenderSettings::emissiveScale).
    f32 emissiveScale = 1.0f;
    // False: the pass only clears its targets (RenderSettings turns it off this way).
    bool drawInstances = true;
};

// The pass "GBuffer": draws the instances of a RenderView, with the meshes and materials of GpuAssets, into
// the G-buffer. One draw for each part of each instance's mesh, without culling (frustum culling comes in
// M6). Its pipelines come in six variants of shaders/gbuffer.slang: back faces culled, front faces culled
// (for transforms that mirror the mesh) or none (double-sided materials), each opaque or with an alpha mask.
// Created after the Device and destroyed before it.
class GBufferPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "GBuffer";

    // Creates the pipelines; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<GBufferPass> create(rhi::Device& device, const GBufferPassDesc& desc);
    // Destroys the pipelines and the buffers; the device lets them go once the GPU has finished with them.
    ~GBufferPass();
    GBufferPass(GBufferPass&& other) noexcept;
    GBufferPass& operator=(GBufferPass&& other) noexcept;
    GBufferPass(const GBufferPass&) = delete;
    GBufferPass& operator=(const GBufferPass&) = delete;

    // Adds the pass to `graph`: it clears the targets (hdr to params.background, depth to the far plane) and
    // draws every instance of `view` whose mesh `assets` has, seen by the camera of `frameConstants`: the
    // address FrameConstantsBuffer::write returned for this frame. The data of the instances goes into a
    // buffer of this frame now, so call it once per frame, before executing the graph (the buffers rotate
    // over rhi::kFramesInFlight frames); `view` and `assets` must live until the graph has executed.
    // Instances whose mesh is not in `assets` are skipped. Returns false (logged) when the buffer of the
    // instances cannot be created; then the pass only clears.
    bool addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                 const RenderView& view, const GpuAssets& assets, const GBufferPassParams& params);

    // About the last addPass: the draw calls recorded, and the instances skipped because their mesh is
    // unknown.
    [[nodiscard]] u32 drawCount() const;
    [[nodiscard]] u32 skippedInstances() const;

private:
    struct Impl;
    explicit GBufferPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
