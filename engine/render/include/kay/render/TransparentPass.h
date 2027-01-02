// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

struct TransparentPassDesc
{
    // SPIR-V of shaders/forward.slang (bin/shaders/forward.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // SPIR-V of shaders/gbuffer.slang (bin/shaders/gbuffer.spv), whose vertex shader the pass uses. Copied.
    std::span<const std::byte> vertexShader;
    // The files they came from, both or neither, so that Device::reloadShaders rebuilds the pipelines when
    // they change (F5).
    std::filesystem::path shaderPath;
    std::filesystem::path vertexShaderPath;
};

// What a frame of the pass needs besides what it draws.
struct TransparentPassParams
{
    // The lights of the frame, as LightingPass::addPass returned them. With those of LightingPass::noLights
    // the transparent surfaces show only the light they emit, as the opaque ones do when "Lighting" is off.
    FrameLights lights;
    // As in GBufferPassParams.
    f32 emissiveScale = 1.0f;
    std::optional<math::Frustum> frustum;
    std::optional<DetailView> detail;
    // The frame has the TAA: when something has moved the pass also writes the mask that addPass returns.
    bool taa = false;
    // The camera has moved since the frame before.
    bool cameraMoved = false;
};

// The pass "Transparent": draws the parts of a FrameGeometry whose material is transparent
// (assets::AlphaMode::Blend) over the image of the pass "Lighting", from the farthest to the nearest. Each
// fragment computes its own light (forward rendering), with the materials, the BRDF, the lights, their
// clusters and the shadow of the opaque surfaces (shaders/forward.slang), and its alpha says how much of what
// is behind it covers, reflections included, as glTF asks. Tested against the depth of the G-buffer, which it
// does not write.
//
// The order is that of the centers of the boxes of the meshes; the parts of one mesh stay in the order of the
// file. A double-sided part is drawn twice, first its back faces and then the front ones. Surfaces that cross
// each other, or a large one around a small one, can come out in the wrong order. No refraction
// (KHR_materials_transmission). With MSAA the pass draws at one sample per pixel: the edges of the
// transparent surfaces are not antialiased. Created after the Device and destroyed before it.
class TransparentPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Transparent";
    // Of the mask for the TAA: one value from 0 to 1.
    static constexpr rhi::Format kReactiveFormat = rhi::Format::R8Unorm;

    // Creates the pipelines; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<TransparentPass> create(rhi::Device& device,
                                                               const TransparentPassDesc& desc);
    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~TransparentPass();
    TransparentPass(TransparentPass&& other) noexcept;
    TransparentPass& operator=(TransparentPass&& other) noexcept;
    TransparentPass(const TransparentPass&) = delete;
    TransparentPass& operator=(const TransparentPass&) = delete;

    // Adds the pass to `graph`, after the last one that writes targets.hdr and before those that read the
    // finished image. `targets`, `frameConstants`, `geometry` and `assets` are those of GBufferPass::addPass
    // in the same frame, and must live, unchanged, until the graph has executed. When the camera sees nothing
    // transparent it adds nothing. With params.taa, when the camera or one of the parts has moved, it returns
    // the mask for UpscalerParams::reactive; otherwise an invalid texture. Call it once per frame.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                                       const FrameGeometry& geometry, const GpuAssets& assets,
                                       const TransparentPassParams& params);

    // About the last addPass: the draw calls, two for a double-sided part; the parts left out because
    // params.frustum does not see them; and the triangles of the draw calls.
    [[nodiscard]] u32 drawCount() const;
    [[nodiscard]] u32 culledCount() const;
    [[nodiscard]] u64 triangleCount() const;
    // The bytes of system memory that the lists of what to draw hold.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    explicit TransparentPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
