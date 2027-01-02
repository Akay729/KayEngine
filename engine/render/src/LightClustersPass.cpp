// SPDX-License-Identifier: MIT
#include "kay/render/LightClustersPass.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "FrameUploadBuffer.h"
#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderSettings.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The clusters of a group of threads (kGroupColumns, kGroupRows and kGroupSlices in
// shaders/light_clusters.slang).
constexpr std::array<u32, 3> kGroupClusters = {4, 3, 4};
static_assert(LightClustersPass::kColumns % kGroupClusters[0] == 0 &&
              LightClustersPass::kRows % kGroupClusters[1] == 0 &&
              LightClustersPass::kSlices % kGroupClusters[2] == 0);

[[nodiscard]] rhi::BufferDesc lightBufferDesc()
{
    rhi::BufferDesc desc;
    desc.size = 64 * sizeof(GpuClusterLight);
    desc.memory = rhi::MemoryType::Upload;
    desc.debugName = "Lights, for the clusters";
    return desc;
}

} // namespace

f32 lightReach(const RenderLight& light)
{
    if (light.range > 0.0f)
    {
        return light.range;
    }
    const f32 brightest = std::max({light.color.r, light.color.g, light.color.b}) * light.intensity;
    return std::sqrt(std::max(brightest, 0.0f) / kMinClusterIlluminance);
}

struct LightClustersPass::Impl
{
    explicit Impl(rhi::Device& owner) : device(&owner), lightBuffer(owner, lightBufferDesc()) {}

    rhi::Device* device = nullptr;
    rhi::PipelineHandle pipeline;
    FrameUploadBuffer lightBuffer;
    // The lists, written and read by the GPU within a frame: one buffer for all the frames, made again when
    // maxLights changes.
    rhi::BufferHandle clusters;
    u32 maxLights = 0;
    // What the GPU counts, one for each frame in flight: addPass reads the one of the frame that finished
    // kFramesInFlight frames ago, then gives it to this frame.
    struct Readback
    {
        rhi::BufferHandle buffer;
        bool written = false; // a frame has been recorded with it
    };
    std::array<Readback, rhi::kFramesInFlight> readbacks{};
    u32 nextReadback = 0;
    std::optional<LightClusterStatistics> statistics;
    u32 lightCount = 0;
    u32 warnedMaxLights = 0; // the maxLights of the last warning about full clusters

    void destroy()
    {
        device->destroyPipeline(pipeline); // invalid handles are ignored
        pipeline = {};
        device->destroyBuffer(clusters);
        clusters = {};
        for (Readback& readback : readbacks)
        {
            device->destroyBuffer(readback.buffer);
            readback = Readback{};
        }
    }

    // Makes the buffer of the lists when there is none for this length.
    [[nodiscard]] bool resize(u32 lights)
    {
        if (clusters && lights == maxLights)
        {
            return true;
        }
        device->destroyBuffer(clusters); // the device keeps it until the frames in flight have finished
        rhi::BufferDesc desc;
        // Each list: how many lights it has, the lights, and a 0 (clusterListStart in common/clusters.slang).
        desc.size = u64{kClusterCount} * (lights + 2) * sizeof(u32);
        desc.debugName = "Light clusters";
        clusters = device->createBuffer(desc);
        maxLights = lights;
        return clusters.isValid();
    }

    void read(Readback& readback)
    {
        const std::span<std::byte> memory = device->mappedMemory(readback.buffer);
        if (readback.written)
        {
            GpuClusterStatistics counted;
            std::memcpy(&counted, memory.data(), sizeof(counted));
            statistics = LightClusterStatistics{counted.most, counted.overflowed,
                                                static_cast<f32>(counted.entries) / f32{kClusterCount}};
        }
        // The GPU adds to zeros.
        const GpuClusterStatistics empty;
        std::memcpy(memory.data(), &empty, sizeof(empty));
        readback.written = true;
    }
};

std::optional<LightClustersPass> LightClustersPass::create(rhi::Device& device,
                                                           const LightClustersPassDesc& desc)
{
    auto impl = std::make_unique<Impl>(device);
    rhi::ComputePipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.debugName = kName;
    impl->pipeline = device.createComputePipeline(pipelineDesc);
    bool complete = impl->pipeline.isValid();
    for (Impl::Readback& readback : impl->readbacks)
    {
        rhi::BufferDesc readbackDesc;
        readbackDesc.size = sizeof(GpuClusterStatistics);
        readbackDesc.memory = rhi::MemoryType::Readback;
        readbackDesc.debugName = "Light clusters, for the CPU";
        readback.buffer = device.createBuffer(readbackDesc);
        complete = complete && readback.buffer;
    }
    if (!complete)
    {
        impl->destroy();
        return std::nullopt; // the device has logged why
    }
    return LightClustersPass(std::move(impl));
}

LightClustersPass::LightClustersPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

LightClustersPass::~LightClustersPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

LightClustersPass::LightClustersPass(LightClustersPass&& other) noexcept = default;

LightClustersPass& LightClustersPass::operator=(LightClustersPass&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroy();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

std::optional<LightClusters> LightClustersPass::addPass(RenderGraph& graph, u64 frameConstants,
                                                        const math::Mat4& view, const math::Mat4& projection,
                                                        std::span<const RenderLight> lights, u32 maxLights)
{
    KAY_PROFILE_ZONE("Light clusters");
    KAY_ASSERT_MSG(m_impl != nullptr, "LightClustersPass::addPass on a moved-from pass");
    KAY_ASSERT_MSG(maxLights > 0, "LightClustersPass::addPass: a list must hold a light");
    Impl& impl = *m_impl;
    lights = lights.first(std::min<usize>(lights.size(), LightingPass::kMaxLights));
    const rhi::BufferHandle buffer =
        impl.lightBuffer.take(std::max<usize>(lights.size(), 1) * sizeof(GpuClusterLight));
    if (!buffer || !impl.resize(maxLights))
    {
        return std::nullopt; // the device has logged why
    }

    const std::span<std::byte> memory = impl.device->mappedMemory(buffer);
    const math::Frustum frustum = math::Frustum::fromViewProjection(projection * view);
    const math::Mat3 rotation(view);
    impl.lightCount = 0;
    for (usize i = 0; i < lights.size(); ++i)
    {
        const RenderLight& light = lights[i];
        const f32 reach = lightReach(light);
        if (light.type == assets::LightType::Directional ||
            !frustum.intersects(math::Sphere{light.position, reach}))
        {
            continue;
        }
        GpuClusterLight out;
        out.position = math::Vec3(view * math::Vec4(light.position, 1.0f));
        out.radius = reach;
        if (light.type == assets::LightType::Spot)
        {
            out.direction = rotation * light.direction;
            out.cosOuter = std::cos(light.outerConeAngle);
            out.sinOuter = std::sin(light.outerConeAngle);
        }
        out.light = static_cast<u32>(i);
        std::memcpy(memory.data() + usize{impl.lightCount} * sizeof(out), &out, sizeof(out));
        ++impl.lightCount;
    }

    Impl::Readback& readback = impl.readbacks[impl.nextReadback];
    impl.nextReadback = (impl.nextReadback + 1) % rhi::kFramesInFlight;
    impl.read(readback);
    if (impl.statistics && impl.statistics->overflowed > 0 && impl.warnedMaxLights != maxLights)
    {
        logWarn(
            "Light clusters: {} clusters have more than {} lights, up to {}: there the lights that do not "
            "fit are missing (r.clusterMaxLights)",
            impl.statistics->overflowed, maxLights, impl.statistics->most);
        impl.warnedMaxLights = maxLights;
    }

    LightClustersPushConstants constants;
    constants.frame = frameConstants;
    constants.lights = impl.device->bufferAddress(buffer);
    constants.clusters = impl.device->bufferAddress(impl.clusters);
    constants.statistics = impl.device->bufferAddress(readback.buffer);
    constants.lightCount = impl.lightCount;
    constants.maxLights = maxLights;
    graph.addPass(kName).execute(
        [constants, pipeline = impl.pipeline, clusters = impl.clusters,
         counted = readback.buffer](rhi::CommandList& commands)
        {
            // The graph knows textures only: the barriers of the buffers are recorded here. This one waits
            // for the frame before, whose passes read the lists.
            commands.bufferBarriers(std::array{clusters});
            commands.bindPipeline(pipeline);
            commands.pushConstants(constants);
            commands.dispatch(kColumns / kGroupClusters[0], kRows / kGroupClusters[1],
                              kSlices / kGroupClusters[2]);
            commands.bufferBarriers(std::array{clusters, counted});
        });
    return LightClusters{impl.clusters, constants.clusters, maxLights};
}

std::optional<LightClusterStatistics> LightClustersPass::statistics() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->statistics;
}

u32 LightClustersPass::lightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightCount;
}

} // namespace kay::render
