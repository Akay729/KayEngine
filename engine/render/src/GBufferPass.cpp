// SPDX-License-Identifier: MIT
#include "kay/render/GBufferPass.h"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The name of a pipeline's cull mode, for its debug name.
[[nodiscard]] std::string_view cullName(rhi::CullMode cullMode)
{
    switch (cullMode)
    {
        case rhi::CullMode::None:
            return "none";
        case rhi::CullMode::Back:
            return "back";
        case rhi::CullMode::Front:
            return "front";
    }
    KAY_UNREACHABLE();
    return {};
}

} // namespace

struct GBufferPass::Impl
{
    rhi::Device* device = nullptr;
    // By the number of the PartVariant: without the velocity target, then with it.
    std::array<std::array<rhi::PipelineHandle, kPartVariantCount>, 2> pipelines{};
    // About the last addPass: the parts to draw, as numbers into FrameGeometry::parts, which its pass
    // function records, and how many it left out.
    std::vector<u32> visible;
    u32 culled = 0;

    void destroy()
    {
        for (const auto& group : pipelines)
        {
            for (const rhi::PipelineHandle pipeline : group)
            {
                device->destroyPipeline(pipeline);
            }
        }
        pipelines = {};
    }
};

GBufferTargets createGBufferTargets(RenderGraph& graph, platform::Extent2D size, rhi::TextureUsage extraUsage,
                                    bool velocity)
{
    const auto target = [&](rhi::Format format, const char* name)
    {
        return graph.createTexture(TransientTextureDesc{size.width, size.height, format, extraUsage, name});
    };
    GBufferTargets targets;
    targets.albedo = target(kGBufferAlbedoFormat, "GBuffer albedo");
    targets.normal = target(kGBufferNormalFormat, "GBuffer normal");
    targets.material = target(kGBufferMaterialFormat, "GBuffer material");
    targets.hdr = target(kGBufferHdrFormat, "HDR");
    targets.depth = target(kGBufferDepthFormat, "Depth");
    if (velocity)
    {
        targets.velocity = target(kGBufferVelocityFormat, "Velocity");
    }
    targets.size = size;
    return targets;
}

std::optional<GBufferPass> GBufferPass::create(rhi::Device& device, const GBufferPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    for (u32 withVelocity = 0; withVelocity < 2; ++withVelocity)
    {
        for (u32 index = 0; index < kPartVariantCount; ++index)
        {
            const PartVariant variant = PartVariant::fromIndex(index);
            rhi::GraphicsPipelineDesc pipelineDesc;
            pipelineDesc.shader = desc.shader;
            pipelineDesc.shaderPath = desc.shaderPath;
            pipelineDesc.vertexEntryPoint = withVelocity != 0 ? "vsMainVelocity" : "vsMain";
            pipelineDesc.fragmentEntryPoint = std::format("psMain{}{}", variant.masked ? "Masked" : "",
                                                          withVelocity != 0 ? "Velocity" : "");
            pipelineDesc.colorFormats = {kGBufferAlbedoFormat, kGBufferNormalFormat, kGBufferMaterialFormat,
                                         kGBufferHdrFormat};
            if (withVelocity != 0)
            {
                pipelineDesc.colorFormats.push_back(kGBufferVelocityFormat);
            }
            pipelineDesc.depthFormat = kGBufferDepthFormat;
            pipelineDesc.depthTest = true;
            pipelineDesc.depthWrite = true;
            pipelineDesc.cullMode = variant.cullMode;
            pipelineDesc.debugName =
                std::format("GBuffer, cull {}{}{}", cullName(variant.cullMode),
                            variant.masked ? ", masked" : "", withVelocity != 0 ? ", velocity" : "");
            impl->pipelines[withVelocity][index] = device.createGraphicsPipeline(pipelineDesc);
            if (!impl->pipelines[withVelocity][index])
            {
                impl->destroy();
                return std::nullopt; // createGraphicsPipeline has logged why
            }
        }
    }
    return GBufferPass(std::move(impl));
}

GBufferPass::GBufferPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

GBufferPass::~GBufferPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

GBufferPass::GBufferPass(GBufferPass&& other) noexcept = default;

GBufferPass& GBufferPass::operator=(GBufferPass&& other) noexcept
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

void GBufferPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                          const FrameGeometry& geometry, const GpuAssets& assets,
                          const GBufferPassParams& params)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    impl.visible.clear();
    impl.culled = 0;

    std::array<f32, 4> background = params.background;
    for (f32& channel : background)
    {
        channel = std::min(channel, kMaxHdr);
    }
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(targets.albedo, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.normal, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.material, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.hdr, rhi::LoadOp::Clear, background)
        .depthAttachment(targets.depth, rhi::LoadOp::Clear);
    const bool withVelocity = targets.velocity.isValid();
    if (withVelocity)
    {
        pass.colorAttachment(targets.velocity, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    if (!params.drawInstances)
    {
        return; // a pass without a function only clears its targets
    }
    geometry.partsInside(params.frustum, impl.visible);
    impl.culled = static_cast<u32>(geometry.parts().size() - impl.visible.size());
    if (impl.visible.empty())
    {
        return;
    }

    GBufferPushConstants constants;
    constants.frame = frameConstants;
    constants.instances = geometry.instanceData();
    constants.materials = impl.device->bufferAddress(assets.materialBuffer());
    constants.emissiveScale = params.emissiveScale;
    pass.execute(
        [&impl, &geometry, &assets, constants, withVelocity](rhi::CommandList& commands) mutable
        {
            const auto& pipelines = impl.pipelines[withVelocity ? 1 : 0];
            const std::span<const FramePart> parts = geometry.parts();
            u32 boundVariant = kPartVariantCount;
            u32 boundMesh = std::numeric_limits<u32>::max();
            for (const u32 number : impl.visible)
            {
                const FramePart& part = parts[number];
                if (part.variant != boundVariant)
                {
                    commands.bindPipeline(pipelines[part.variant]);
                    boundVariant = part.variant;
                }
                const GpuMesh& mesh = assets.mesh(part.mesh);
                if (part.mesh != boundMesh)
                {
                    commands.bindIndexBuffer(mesh.indices, rhi::IndexType::U32);
                    constants.vertices = impl.device->bufferAddress(mesh.vertices);
                    boundMesh = part.mesh;
                }
                const GpuMeshPart& range = mesh.parts[part.part];
                constants.instance = part.instance;
                constants.material = range.material;
                constants.flags = part.mirrored ? kInstanceMirrored : 0u;
                commands.pushConstants(constants);
                commands.drawIndexed(range.indexCount, 1, range.firstIndex);
            }
        });
}

u32 GBufferPass::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->visible.size());
}

u32 GBufferPass::culledCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->culled;
}

} // namespace kay::render
