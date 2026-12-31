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
#include "kay/render/RenderView.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

// The least light, in lux, that counts for a light without a range: the clusters farther than that from it do
// not have it. Less than a tenth of what the full moon gives, far below what an exposure for a room shows.
inline constexpr f32 kMinClusterIlluminance = 0.01f;

// How far a point or spot light reaches, in meters: its range or, without one, where its light falls to
// kMinClusterIlluminance.
[[nodiscard]] f32 lightReach(const RenderLight& light);

struct LightClustersPassDesc
{
    // SPIR-V of shaders/light_clusters.slang (bin/shaders/light_clusters.spv). Copied: it can be freed
    // afterwards.
    std::span<const std::byte> shader;
    // The file `shader` came from, so that Device::reloadShaders rebuilds the pipeline when it changes (F5).
    std::filesystem::path shaderPath;
};

// The lists of a frame, for the passes that read them (LightingParams, GBufferViewParams).
struct LightClusters
{
    rhi::BufferHandle buffer; // valid until the next addPass
    u64 address = 0;          // Device::bufferAddress of it
    u32 maxLights = 0;        // that a list holds
};

// About the lists of a frame, as the GPU counted them.
struct LightClusterStatistics
{
    u32 most = 0;          // lights in the fullest cluster, with those that did not fit
    u32 overflowed = 0;    // clusters with more lights than LightClusterSettings::maxLights
    f32 averageLights = 0; // in a cluster
};

// The pass "LightClusters": divides the view into kColumns x kRows x kSlices clusters, tiles of the image
// times slices of the distance, and writes for each the list of the point and spot lights that reach it, so
// that "Lighting" computes for each pixel only the lights of its cluster. A compute shader
// (shaders/light_clusters.slang) that rebuilds everything at every frame. The directional lights reach every
// cluster and are in no list. Created after the Device and destroyed before it.
class LightClustersPass
{
public:
    // The pass's name in the graph, in the debug panel and in the statistics.
    static constexpr std::string_view kName = "LightClusters";
    // The grid, as in shaders/common/clusters.slang.
    static constexpr u32 kColumns = 16;
    static constexpr u32 kRows = 9;
    static constexpr u32 kSlices = 24;
    static constexpr u32 kClusterCount = kColumns * kRows * kSlices;

    // Creates the pipeline and the buffers of the statistics; nullopt (logged) when they cannot be created.
    [[nodiscard]] static std::optional<LightClustersPass> create(rhi::Device& device,
                                                                 const LightClustersPassDesc& desc);
    // Destroys the pipeline and the buffers; the device lets them go once the GPU has finished with them.
    ~LightClustersPass();
    LightClustersPass(LightClustersPass&& other) noexcept;
    LightClustersPass& operator=(LightClustersPass&& other) noexcept;
    LightClustersPass(const LightClustersPass&) = delete;
    LightClustersPass& operator=(const LightClustersPass&) = delete;

    // Adds the pass to `graph`, before those that read the lists. `frameConstants` is the address
    // FrameConstantsBuffer::write returned for this frame, `view` and `projection` the matrices it was given,
    // with the jitter. The lists hold the lights as indices into `lights`, in order; those beyond
    // LightingPass::kMaxLights are ignored, and of a cluster with more than `maxLights`
    // (LightClusterSettings::maxLights) only the first are kept: the log says so, once for each value of
    // `maxLights`, some frames later. Call it once per frame, before executing the graph; `graph` must live
    // until it has executed. nullopt (logged) when a buffer cannot be created.
    [[nodiscard]] std::optional<LightClusters> addPass(RenderGraph& graph, u64 frameConstants,
                                                       const math::Mat4& view, const math::Mat4& projection,
                                                       std::span<const RenderLight> lights, u32 maxLights);

    // What the GPU counted rhi::kFramesInFlight frames before the last addPass; nullopt in the first frames.
    [[nodiscard]] std::optional<LightClusterStatistics> statistics() const;
    // The lights of the last addPass that the GPU compared with the clusters: the point and spot lights that
    // the camera's frustum touches.
    [[nodiscard]] u32 lightCount() const;

private:
    struct Impl;
    explicit LightClustersPass(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
