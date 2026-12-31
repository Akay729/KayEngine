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
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Texture.h"

namespace kay::rhi
{
class Device;
}

namespace kay::render
{

class FrameGeometry;
class GpuAssets;

// Format of the shadow map: depth in 32-bit floats, with reversed Z.
inline constexpr rhi::Format kShadowMapFormat = rhi::Format::D32Float;

// The near plane of the projection of every light, in meters: what is nearer to the light casts no shadow.
inline constexpr f32 kShadowNearPlane = 0.05f;

// The widest half angle of a shadow map, in radians (80°): a spot light with a wider cone casts its shadow
// only within it, and lights the rest without one.
inline constexpr f32 kMaxShadowHalfAngle = 1.3962634f;

// What the shadow map of a spot light sees: a perspective from the light along its axis, as wide as its outer
// cone and a margin, with reversed Z and the far plane at infinity, as the camera.
struct ShadowCamera
{
    math::Mat4 view{1.0f};
    math::Mat4 projection{1.0f};
    math::Mat4 clipFromWorld{1.0f}; // projection * view
    f32 halfAngle = 0.0f;           // of the projection, in radians, at most kMaxShadowHalfAngle
};

// The camera of the shadow map of `light`, a spot light.
[[nodiscard]] ShadowCamera shadowCamera(const RenderLight& light);

// What the pass "Lighting" needs of a shadow map (LightingParams::shadow).
struct ShadowMap
{
    GraphTexture texture;           // as ShadowPass::addPass returns it
    u32 light = 0;                  // the light that casts the shadow, into the lights of the RenderView
    math::Mat4 clipFromWorld{1.0f}; // ShadowCamera::clipFromWorld
    f32 halfAngle = 0.0f;           // ShadowCamera::halfAngle
    u32 side = 0;                   // in texels
    ShadowFilter filter = ShadowFilter::Pcf3x3;
    f32 normalOffset = 0.0f; // ShadowSettings::normalOffset, in texels
};

struct ShadowPassDesc
{
    // SPIR-V of shaders/shadow.slang (bin/shaders/shadow.spv). Copied: it can be freed afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipelines when it changes (F5).
    std::filesystem::path shaderPath;
};

// The pass "Shadow": draws into a shadow map the depth of the meshes that the light casting the shadow sees.
// The parts come from FrameGeometry, chosen with the frustum of the light (FrameGeometry::partsInside), and
// each is drawn with the cull mode of its variant, as in the pass "GBuffer": those with an alpha mask
// discard by it, double-sided ones that are not solids have no culling. The depth moves away from the light
// by the depth bias and the slope bias of ShadowSettings, against acne. Created after the Device and
// destroyed before it.
class ShadowPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "Shadow";

    // Creates the pipelines; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<ShadowPass> create(rhi::Device& device, const ShadowPassDesc& desc);

    // Destroys the pipelines; the device lets them go once the GPU has finished with them.
    ~ShadowPass();
    ShadowPass(ShadowPass&& other) noexcept;
    ShadowPass& operator=(ShadowPass&& other) noexcept;
    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;

    // Adds the pass to `graph`: draws into a new shadow map, settings.side() texels a side, the parts of
    // `geometry` that `camera` sees, whose meshes and materials are in `assets`, and returns it. With
    // `maxDetailError` each part has the simplest of its levels of detail that is off by no more than that,
    // in texels of the shadow map seen from the light. Call it after FrameGeometry::update, once per frame;
    // `graph` must live until it has executed.
    [[nodiscard]] GraphTexture addPass(RenderGraph& graph, const FrameGeometry& geometry,
                                       const GpuAssets& assets, const ShadowCamera& camera,
                                       const ShadowSettings& settings,
                                       std::optional<f32> maxDetailError = std::nullopt);

    // About the last addPass: the parts drawn into the shadow map, and those its frustum left out.
    [[nodiscard]] u32 drawCount() const;
    [[nodiscard]] u32 culledCount() const;
    [[nodiscard]] u64 triangleCount() const;
    // The bytes of system memory that the list of the parts to draw holds.
    [[nodiscard]] u64 systemMemoryBytes() const;

private:
    struct Impl;
    explicit ShadowPass(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
